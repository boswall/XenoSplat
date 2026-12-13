#include "screens_run.h"

#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "checks.h"
#include "files.h"
#include "pixels.h"
#include "screens.h"
#include "xsdk/gpu.h"
#include "xsdk/kernel.h"
#include "xsdk/log.h"
#include "xsdk/present.h"
#include "xsdk/text.h"

enum {
	SCREENS_TXT_BYTES = 1024,
	// Frames the script flies forward to move the camera from where it was.
	FLY_FRAMES = 30,
	FULL_STICK = 32767,
	// Scene swaps the leak check makes between measuring memory.
	SWAPS = 10,
	// The most frames a load may take: ten seconds of them.
	LOAD_FRAMES = 600,
	// Frames past a load that its credit should be gone by: five seconds and a tenth.
	CREDIT_GONE_FRAMES = SCREENS_CREDIT_SECONDS * 60 + 6,
	// The fewest pixels of the loading screen's bar along its row: more than half the frame's width, which no line of
	// text the screens draw there would reach in either colour alone.
	BAR_PIXELS = CORE_FRAME_WIDTH / 2,
	// Frames flown with the Stats overlay at everything, past a perf: line's period, so that its figures can be read
	// beside that line's.
	OVERLAY_FRAMES = (PERF_PERIOD_S + 1) * 60,
	SETTINGS_BYTES = 64,
};

// The clock the script steps: a 60 Hz frame each frame.
static const double frame_seconds = 1.0 / 60.0;

// The Scenes folder's Scene files, in the order the browser should list them: case ignored, so "Many" comes after
// "grid" and "Overlap" after "one_splat", where comparing bytes would put both capitals first. truncated.xsplat is
// broken_truncated.xsplat, cut short.
static const char *const scenes_folder = "scenes";
static const char *const scenes_order[] = { "grid.xsplat", "Many.xsplat", "one_splat.xsplat", "Overlap.XSPLAT",
	"truncated.xsplat" };
enum { SCENES_COUNT = sizeof scenes_order / sizeof scenes_order[0] };
// The entries the script loads, and the first two's expected-pixels files, rendered from their Start cameras. The
// memory check loads the biggest, Many, under a cap that can't hold it.
enum { FIRST_ENTRY = 2, SECOND_ENTRY = 3, BROKEN_ENTRY = 4, BIG_ENTRY = 1 };
static const char *const first_pixels = "scenes/one_splat.pixels";
static const char *const second_pixels = "scenes/Overlap.pixels";
// What the screens should draw, worked out by hand from the Test scenes' Scene info (converter/splatconv/
// testscenes.py): the browser's rows under the list for its first two entries, title, Splat count and licence; the
// credit after one_splat's load; the info page's licence rows, and the first row of Overlap's attribution, its CJK
// characters and emoji drawn as "?", wrapped at the row's 57 cells.
static const char *const grid_detail[SCREENS_DETAIL_ROWS] = { "Test scene grid", "28 Splats", "CC0 1.0" };
static const char *const many_detail[SCREENS_DETAIL_ROWS] = { "Test scene many", "12,288 Splats",
	"No licence given" };
static const char one_splat_credit[] = "Test scene one_splat \xC2\xB7 CC0 1.0";
static const char licence_row[] = "Licence: CC0 1.0";
static const char no_licence_row[] = "Licence: No licence given";
static const char attribution_row[] = "Attribution: ?? ? Three stacks of Splats, red over green";
// The first Scene's background, which the pause menu's backdrop dims to the same black.
static const uint32_t first_background_argb = 0xFF000000;

// The settings file the screens read and write, beside the title.
static const char *const settings_file = "settings.txt";

typedef struct {
	Screens screens;
	// Times every frame, for the Stats overlay, and logs perf: lines to read its figures beside while it's at
	// everything.
	Perf perf;
	uint32_t frame;
	double seconds;
	// The frame being presented, once frame has drawn and resolved it.
	uint32_t address;
} Run;

bool screens_run_asked(void)
{
	uint8_t *data = NULL;
	uint32_t bytes = 0;
	const NTSTATUS status = files_read("screens.txt", SCREENS_TXT_BYTES, &data, &bytes);
	free(data);
	return NT_SUCCESS(status);
}

// One frame under the pad: the screens' update, then their draw, resolved. The frame stays open for its checks, until
// xsdk_present_end. False, with the failure logged, if the frame couldn't be begun.
static bool draw_open_frame(Run *run, uint16_t buttons, int16_t stick_y, bool exact, ScreensEvents *events)
{
	ScreensInput input = { .pad = { .buttons = buttons, .thumb_ly = stick_y }, .seconds = run->seconds };
	run->seconds += frame_seconds;
	const ScreensEvents happened = screens_update(&run->screens, &input);
	if (events)
		*events = happened;
	const NTSTATUS status = xsdk_present_begin(&run->address, CORE_BEGIN_TIMEOUT_MS);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: xsdk_present_begin failed: 0x%08X", (unsigned)status);
		return false;
	}
	perf_frame_start(&run->perf, run->frame);
	screens_draw(&run->screens, exact);
	xsdk_gpu_resolve(run->address, CORE_FRAME_WIDTH, CORE_FRAME_HEIGHT, screens_background(&run->screens));
	perf_frame_end(&run->perf, run->frame++);
	return true;
}

// A frame nothing checks, ended.
static bool tick(Run *run, uint16_t buttons, int16_t stick_y, ScreensEvents *events)
{
	if (!draw_open_frame(run, buttons, stick_y, false, events))
		return false;
	xsdk_present_end();
	return true;
}

// Presses the buttons for a frame and lets go of them the next, giving the pressing frame's events.
static bool press(Run *run, uint16_t buttons, ScreensEvents *events)
{
	return tick(run, buttons, 0, events) && tick(run, 0, 0, NULL);
}

// The screens on a folder with no Scene file, whose message should start with opening and name the folder: checks the
// message's words and its pixels, and that Back ends the screens. False if a frame couldn't be begun.
static bool run_no_scenes(Run *run, const Core *core, const char *folder, const char *opening)
{
	char name[160];
	// The first frame shows eDRAM as it was; the next is the browser's.
	bool ran = NT_SUCCESS(screens_open(&run->screens, core, folder, settings_file, &run->perf)) &&
		tick(run, 0, 0, NULL) && draw_open_frame(run, 0, 0, false, NULL);
	if (ran) {
		char message[512];
		screens_message(&run->screens, message, sizeof message);
		xsdk_log_write("splat: the browser on %s says: %s", folder, message);
		snprintf(name, sizeof name, "the browser on %s lists nothing and says \"%s\", naming the folder", folder,
			opening);
		check(name, screens_list(&run->screens)->count == 0 && strncmp(message, opening, strlen(opening)) == 0 &&
				strstr(message, folder) != NULL);
		snprintf(name, sizeof name, "the browser on %s shows its message", folder);
		ran = check_text_row(run->address, SCREENS_LIST_TOP + SCREENS_ROW / 2, SCREENS_BACKGROUND_ARGB,
			SCREENS_TEXT_ARGB, name);
		xsdk_present_end();
	}
	ScreensEvents events;
	if (ran && (ran = press(run, INPUT_GAMEPAD_BACK, &events))) {
		snprintf(name, sizeof name, "Back in the browser on %s ends the screens", folder);
		check(name, events.ended);
	}
	screens_close(&run->screens);
	return ran;
}

// The hash of text as the screens draw it, a row at their size in their text's colour, from a frame of its own drawn
// at y: the reference a row of a screen is checked against. The frame's resolve clears to the screens' background,
// as theirs does, so that their next frame draws over what they expect.
static bool reference_hash(Run *run, uint32_t y, const char *text, uint32_t *hash)
{
	uint32_t address;
	const NTSTATUS status = xsdk_present_begin(&address, CORE_BEGIN_TIMEOUT_MS);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: xsdk_present_begin failed: 0x%08X", (unsigned)status);
		return false;
	}
	xsdk_gpu_set_target(CORE_FRAME_WIDTH, CORE_FRAME_HEIGHT);
	xsdk_text_draw(SCREENS_SAFE_LEFT, (int32_t)y, SCREENS_SCALE, SCREENS_TEXT_ARGB, text);
	xsdk_gpu_resolve(address, CORE_FRAME_WIDTH, CORE_FRAME_HEIGHT, screens_background(&run->screens));
	uint32_t count = 0;
	const bool hashed = text_hash(address, y, SCREENS_ROW, SCREENS_TEXT_ARGB, hash, &count);
	xsdk_present_end();
	return hashed;
}

// Checks that one of rows rows from top of the frame resolved to address holds exactly the text whose reference hash
// is expected: one check named name. Returns whether it could look.
static bool check_text_among_rows(uint32_t address, uint32_t top, uint32_t rows, uint32_t expected, const char *text,
	const char *name)
{
	bool found = false;
	for (uint32_t row = 0; row < rows && !found; row++) {
		uint32_t hash = 0;
		uint32_t count = 0;
		if (!text_hash(address, top + row * SCREENS_ROW, SCREENS_ROW, SCREENS_TEXT_ARGB, &hash, &count))
			return false;
		found = count > 0 && hash == expected;
	}
	if (!found)
		xsdk_log_write("splat: no row from y %u of %u rows held \"%s\" as drawn on its own", (unsigned)top,
			(unsigned)rows, text);
	check(name, found);
	return true;
}

// Draws a frame and checks one of its rows from top holds text. False if a frame couldn't be begun or read.
static bool check_drawn_text(Run *run, uint32_t top, uint32_t rows, const char *text, const char *name)
{
	uint32_t expected = 0;
	if (!reference_hash(run, top, text, &expected) || !draw_open_frame(run, 0, 0, false, NULL))
		return false;
	const bool looked = check_text_among_rows(run->address, top, rows, expected, text, name);
	xsdk_present_end();
	return looked;
}

// Checks the browser's list of the Scenes folder against scenes_order.
static void check_order(const Run *run)
{
	const FilesList *const list = screens_list(&run->screens);
	bool ordered = list->count == SCENES_COUNT;
	for (uint32_t i = 0; i < list->count; i++) {
		xsdk_log_write("splat: the browser's entry %u: %s", (unsigned)i, list->names[i]);
		ordered = ordered && i < SCENES_COUNT && strcmp(list->names[i], scenes_order[i]) == 0;
	}
	check("the browser lists scenes/'s Scene files alone, in order of name with case ignored", ordered);
}

// Draws a frame and checks, by its pixels, that the list's entry is highlighted: its row holds the highlight's colour,
// and the frame's left edge the background. The browser and the pause menu draw their rows alike. False if the frame
// couldn't be begun or read.
static bool check_row_highlighted(Run *run, uint32_t entry, uint32_t background_argb, const char *name)
{
	if (!draw_open_frame(run, 0, 0, false, NULL))
		return false;
	const uint32_t y = SCREENS_LIST_TOP + entry * SCREENS_ROW + SCREENS_ROW / 2;
	const bool looked = check_text_row(run->address, y, background_argb, SCREENS_HIGHLIGHT_ARGB, name);
	xsdk_present_end();
	return looked;
}

// Highlights entry, in the browser or the pause menu: the left shoulder button to the first, then down.
static bool highlight(Run *run, uint32_t entry)
{
	if (!press(run, INPUT_GAMEPAD_LEFT_SHOULDER, NULL))
		return false;
	for (uint32_t i = 0; i < entry; i++)
		if (!press(run, INPUT_GAMEPAD_DPAD_DOWN, NULL))
			return false;
	return true;
}

// Chooses entry in the browser or the pause menu, giving A's events.
static bool choose(Run *run, uint32_t entry, ScreensEvents *events)
{
	return highlight(run, entry) && press(run, INPUT_GAMEPAD_A, events);
}

// Frames go on until the load A began has loaded or failed, giving the events of the frame it did, and the frames
// after A's it took; a load still going after LOAD_FRAMES is a FAIL.
static bool await_load(Run *run, ScreensEvents *events, uint32_t *frames)
{
	*frames = 0;
	while (!events->loaded && !events->failed) {
		if (++*frames > LOAD_FRAMES) {
			check("a load ended within ten seconds of frames", false);
			return false;
		}
		if (!tick(run, 0, 0, events))
			return false;
	}
	return true;
}

// Chooses the browser's entry and waits for its load to end, giving the events of the frame it did. A's release is
// one of the frames waited, so that a load ending on it is seen.
static bool choose_and_load(Run *run, uint32_t entry, ScreensEvents *events)
{
	uint32_t frames;
	return highlight(run, entry) && tick(run, INPUT_GAMEPAD_A, 0, events) && await_load(run, events, &frames);
}

// From flying: Start, then the menu's entry, giving A's events.
static bool pause_and_choose(Run *run, ScreensMenuEntry entry, ScreensEvents *events)
{
	return press(run, INPUT_GAMEPAD_START, NULL) && choose(run, entry, events);
}

// Checks each row under the list against rows, a check each led by when.
static bool check_detail(Run *run, const char *const rows[SCREENS_DETAIL_ROWS], const char *when)
{
	static const char *const what[SCREENS_DETAIL_ROWS] = { "title", "Splat count", "licence" };
	for (uint32_t row = 0; row < SCREENS_DETAIL_ROWS; row++) {
		char name[160];
		snprintf(name, sizeof name, "%s: the %s under the browser's list", when, what[row]);
		if (!check_drawn_text(run, SCREENS_DETAIL_TOP + row * SCREENS_ROW, 1, rows[row], name))
			return false;
	}
	return true;
}

// The rows under the list: the first entry's title, Splat count and licence, then the second's once the highlight
// moves to it. False if a frame couldn't be begun.
static bool run_detail(Run *run)
{
	return check_detail(run, grid_detail, "the first entry highlighted") && press(run, INPUT_GAMEPAD_DPAD_DOWN, NULL) &&
		check_detail(run, many_detail, "the highlight moved to the second") && press(run, INPUT_GAMEPAD_DPAD_UP, NULL);
}

// Moves through the list: the D-pad and the left stick an entry each, the shoulders a page, stopping at the ends.
// False if a frame couldn't be begun.
static bool run_moves(Run *run)
{
	if (!check_row_highlighted(run, 0, SCREENS_BACKGROUND_ARGB,
			"the browser highlights its first entry"))
		return false;
	if (!press(run, INPUT_GAMEPAD_DPAD_DOWN, NULL) || !tick(run, 0, -FULL_STICK, NULL) || !tick(run, 0, 0, NULL) ||
		!check_row_highlighted(run, 2, SCREENS_BACKGROUND_ARGB,
			"the D-pad and the left stick each move one entry"))
		return false;
	// The list is shorter than a page, so a page's move stops at its end; this can't tell a page from the end.
	if (!press(run, INPUT_GAMEPAD_RIGHT_SHOULDER, NULL) ||
		!check_row_highlighted(run, SCENES_COUNT - 1, SCREENS_BACKGROUND_ARGB,
			"a shoulder button moves a page, stopping at the list's end"))
		return false;
	return press(run, INPUT_GAMEPAD_LEFT_SHOULDER, NULL) &&
		check_row_highlighted(run, 0, SCREENS_BACKGROUND_ARGB,
			"the other shoulder button moves a page back, stopping at the list's start");
}

// Reads an expected-pixels file into data, which the caller frees, and expected. False, with a FAIL, if it can't.
static bool read_pixels(const char *name, uint8_t **data, ExpectedPixels *expected)
{
	uint32_t bytes = 0;
	*data = NULL;
	const NTSTATUS status = files_read(name, PIXELS_MAX_BYTES, data, &bytes);
	char reason[PIXELS_REASON_BYTES];
	if (NT_SUCCESS(status) && pixels_parse(*data, bytes, expected, reason))
		return true;
	xsdk_log_write("splat: %s can't be used: %s: 0x%08X", name,
		NT_SUCCESS(status) ? reason : files_read_failure(status),
		(unsigned)(NT_SUCCESS(status) ? CORE_FILE_CORRUPT : status));
	check("an expected-pixels file the screens run needs was read", false);
	free(*data);
	*data = NULL;
	return false;
}

// Draws a frame from the flight's camera in its own order, and checks its pixels, each check's name led by when.
static bool check_flight_pixels(Run *run, const ExpectedPixels *expected, const char *when)
{
	const CoreScene *const scene = screens_scene(&run->screens);
	if (!draw_open_frame(run, 0, 0, true, NULL))
		return false;
	const bool looked = check_pixels(expected, scene ? scene->name : "no Scene", run->address, when);
	xsdk_present_end();
	return looked;
}

// Draws a frame from the flight's camera in its own order, and hashes it.
static bool flight_hash(Run *run, uint32_t *hash)
{
	if (!draw_open_frame(run, 0, 0, true, NULL))
		return false;
	const bool hashed = frame_hash(run->address, hash);
	xsdk_present_end();
	return hashed;
}

// Flies forward, away from where the camera was, and hashes the frame from there.
static bool fly_away(Run *run, uint32_t *hash)
{
	for (uint32_t i = 0; i < FLY_FRAMES; i++)
		if (!tick(run, 0, FULL_STICK, NULL))
			return false;
	return tick(run, 0, 0, NULL) && flight_hash(run, hash);
}

// Checks that the flight's frame hashes as before: the camera is where it was.
static bool check_same_flight(Run *run, uint32_t before, const char *name)
{
	uint32_t after = 0;
	if (!flight_hash(run, &after))
		return false;
	if (after != before)
		xsdk_log_write("splat: the flight's frame hashed %08X, before %08X", (unsigned)after, (unsigned)before);
	check(name, after == before);
	return true;
}

// Checks that A loaded the Scene file at entry.
static void check_loaded(const Run *run, const ScreensEvents *events, uint32_t entry, const char *name)
{
	const CoreScene *const scene = screens_scene(&run->screens);
	char path[SCREENS_PATH_BYTES];
	snprintf(path, sizeof path, "%s/%s", scenes_folder, scenes_order[entry]);
	xsdk_log_write("splat: A loaded %s", scene ? scene->name : "nothing");
	check(name, events->loaded && scene && strcmp(scene->name, path) == 0);
}

// A on the first Scene: checks A's frame shows the loading screen and the Scene arrives on a later frame, as the load
// runs while frames are presented; then that it loaded, and its pixels from the Start camera. False if a frame
// couldn't be begun.
static bool run_load(Run *run, const ExpectedPixels *first)
{
	ScreensEvents events;
	if (!highlight(run, FIRST_ENTRY) || !draw_open_frame(run, INPUT_GAMEPAD_A, 0, false, &events))
		return false;
	bool looked = check_text_row(run->address, SCREENS_LIST_TOP + SCREENS_ROW / 2, SCREENS_BACKGROUND_ARGB,
		SCREENS_TEXT_ARGB, "A in the browser shows the loading screen");
	// The bar: dim where the load has yet to go, bright where it's been.
	uint32_t dim = 0;
	uint32_t done = 0;
	const uint32_t bar_row = SCREENS_BAR_TOP + SCREENS_ROW / 2;
	looked = looked && row_pixels(run->address, bar_row, SCREENS_HINT_ARGB, NULL, &dim) &&
		row_pixels(run->address, bar_row, SCREENS_TEXT_ARGB, NULL, &done);
	xsdk_present_end();
	if (looked) {
		xsdk_log_write("splat: the loading screen's bar held %u pixels dim and %u bright", (unsigned)dim,
			(unsigned)done);
		check("the loading screen shows a progress bar", dim + done > BAR_PIXELS);
	}
	const bool on_a = events.loaded || events.failed;
	uint32_t frames = 0;
	if (!looked || !await_load(run, &events, &frames))
		return false;
	xsdk_log_write("splat: the load ended %u frames after A's", (unsigned)frames);
	check("the load ends on a frame after A's, frames presented while it runs", !on_a && frames >= 1);
	check_loaded(run, &events, FIRST_ENTRY, "A in the browser loads the highlighted Scene");
	return check_flight_pixels(run, first, "A in the browser, from the Start camera: ");
}

// The credit just after the first load, on the safe area's last row, then gone once its time is up. False if a frame
// couldn't be begun.
static bool run_credit(Run *run)
{
	const uint32_t credit_top = SCREENS_SAFE_BOTTOM - SCREENS_ROW;
	if (!check_drawn_text(run, credit_top, 1, one_splat_credit, "the credit is drawn after a load"))
		return false;
	for (uint32_t i = 0; i < CREDIT_GONE_FRAMES; i++)
		if (!tick(run, 0, 0, NULL))
			return false;
	if (!draw_open_frame(run, 0, 0, false, NULL))
		return false;
	// one_splat's Splat is far above the credit's row, which shows the Scene's background alone once the credit has
	// gone, not even a faded trace of it.
	uint32_t hash = 0;
	uint32_t background = 0;
	const bool looked = text_hash(run->address, credit_top, SCREENS_ROW, first_background_argb, &hash, &background);
	xsdk_present_end();
	if (looked) {
		xsdk_log_write("splat: the credit's row held %u pixels of the background after five seconds, of %u",
			(unsigned)background, (unsigned)(SCREENS_ROW * CORE_FRAME_WIDTH));
		check("the credit is gone once five seconds have passed", background == SCREENS_ROW * CORE_FRAME_WIDTH);
	}
	return looked;
}

// The Stats overlay's rows from the safe area's top, each holding its text or not, in the frame open: rows_with_text of
// them have some, and the next none. False if the frame couldn't be read.
static bool overlay_rows(Run *run, uint32_t *rows_with_text, bool *rest_empty)
{
	*rows_with_text = 0;
	*rest_empty = true;
	for (uint32_t row = 0; row < SCREENS_OVERLAY_ROWS; row++) {
		uint32_t hash = 0;
		uint32_t count = 0;
		if (!text_hash(run->address, SCREENS_SAFE_TOP + row * SCREENS_OVERLAY_ROW, SCREENS_OVERLAY_ROW,
				SCREENS_OVERLAY_ARGB, &hash, &count))
			return false;
		if (count && *rows_with_text == row)
			++*rows_with_text;
		else if (count)
			*rest_empty = false;
	}
	return true;
}

// Checks the overlay's corner holds text on its first rows alone, rows of them (0 for none). False if a frame couldn't
// be begun.
static bool check_overlay(Run *run, uint32_t rows, const char *name)
{
	if (!draw_open_frame(run, 0, 0, false, NULL))
		return false;
	uint32_t with_text = 0;
	bool rest_empty = true;
	const bool looked = overlay_rows(run, &with_text, &rest_empty);
	xsdk_present_end();
	if (looked) {
		xsdk_log_write("splat: the overlay's corner held text on its first %u rows%s", (unsigned)with_text,
			rest_empty ? ", and none after" : ", and more after");
		check(name, with_text == rows && rest_empty);
	}
	return looked;
}

// Checks the settings file holds line.
static void check_settings(const char *line, const char *name)
{
	uint8_t *data = NULL;
	uint32_t bytes = 0;
	const NTSTATUS status = files_read(settings_file, SETTINGS_BYTES, &data, &bytes);
	char held[SETTINGS_BYTES + 1] = "";
	if (NT_SUCCESS(status)) {
		memcpy(held, data, bytes);
		held[bytes] = '\0';
	}
	free(data);
	xsdk_log_write("splat: %s holds \"%s\"", settings_file, held);
	check(name, strcmp(held, line) == 0);
}

// Flying, with no settings file at the screens' opening: the overlay starts off, and each Back steps it to the frame
// rate, to everything and back to off, drawing one line, then all its rows, then nothing in its corner, and writing
// the level each time. At everything it's flown long enough for a perf: line, and its text logged to read beside it.
// False if a frame couldn't be begun.
static bool run_overlay(Run *run)
{
	if (!check_overlay(run, 0, "with no settings file, the overlay starts off, drawing nothing in its corner") ||
		!press(run, INPUT_GAMEPAD_BACK, NULL) ||
		!check_overlay(run, 1, "Back steps the overlay to the frame rate: one line in its corner"))
		return false;
	check_settings("overlay: fps\n", "the frame rate level is written to settings.txt");
	if (!press(run, INPUT_GAMEPAD_BACK, NULL) ||
		!check_overlay(run, SCREENS_OVERLAY_ROWS, "Back steps the overlay to everything: all its rows in its corner"))
		return false;
	check_settings("overlay: all\n", "the everything level is written to settings.txt");
	// perf: lines only here: newlib keeps heap that formatting their numbers can take, which the swaps' heap check
	// would see.
	perf_log_lines(&run->perf, true);
	for (uint32_t i = 0; i < OVERLAY_FRAMES; i++)
		if (!tick(run, 0, 0, NULL))
			return false;
	perf_log_lines(&run->perf, false);
	xsdk_log_write("splat: the overlay says:\n%s", screens_overlay(&run->screens));
	if (!press(run, INPUT_GAMEPAD_BACK, NULL) ||
		!check_overlay(run, 0, "Back steps the overlay back to off: nothing in its corner"))
		return false;
	check_settings("overlay: off\n", "the off level is written to settings.txt");
	return true;
}

// The pause menu over a flight away from the Start camera: Resume, Start and B each return to the flight with the
// camera where it was; Back to the Start camera returns to it; the menu shows the flight dimmed; the info page opens
// and B leaves it. False if a frame couldn't be begun.
static bool run_pause(Run *run, const ExpectedPixels *first)
{
	uint32_t flown = 0;
	if (!fly_away(run, &flown) || !press(run, INPUT_GAMEPAD_START, NULL) ||
		!check_row_highlighted(run, SCREENS_MENU_RESUME, first_background_argb,
			"Start while flying opens the pause menu, Resume highlighted") ||
		!press(run, INPUT_GAMEPAD_A, NULL) ||
		!check_same_flight(run, flown, "Resume in the pause menu returns to the flight, the camera unchanged"))
		return false;
	if (!press(run, INPUT_GAMEPAD_START, NULL) || !press(run, INPUT_GAMEPAD_START, NULL) ||
		!check_same_flight(run, flown, "Start in the pause menu returns to the flight, the camera unchanged"))
		return false;
	if (!press(run, INPUT_GAMEPAD_START, NULL) || !press(run, INPUT_GAMEPAD_B, NULL) ||
		!check_same_flight(run, flown, "B in the pause menu returns to the flight, the camera unchanged"))
		return false;
	if (!pause_and_choose(run, SCREENS_MENU_START_CAMERA, NULL) ||
		!check_flight_pixels(run, first, "Back to the Start camera in the pause menu: "))
		return false;
	// The menu over the Start camera's frame: its middle pixel, which no menu text covers, dimmed.
	if (!press(run, INPUT_GAMEPAD_START, NULL) || !draw_open_frame(run, 0, 0, false, NULL))
		return false;
	const bool looked = check_scaled_pixel(first, 0, BACKDROP_DIM, run->address,
		"the pause menu shows the flight's last frame, dimmed");
	xsdk_present_end();
	if (!looked || !choose(run, SCREENS_MENU_INFO, NULL) || !draw_open_frame(run, 0, 0, false, NULL))
		return false;
	// The info page: text on its first row, and no highlight where the menu's Scene info row was.
	uint32_t text = 0;
	uint32_t highlight = 0;
	const uint32_t info_row = SCREENS_LIST_TOP + SCREENS_MENU_INFO * SCREENS_ROW + SCREENS_ROW / 2;
	const bool info = row_pixels(run->address, SCREENS_LIST_TOP + SCREENS_ROW / 2, SCREENS_TEXT_ARGB, NULL, &text) &&
		row_pixels(run->address, info_row, SCREENS_HIGHLIGHT_ARGB, NULL, &highlight);
	xsdk_present_end();
	if (info) {
		xsdk_log_write("splat: the info page's first row held %u pixels of text; the menu's Scene info row %u of the "
					   "highlight",
			(unsigned)text, (unsigned)highlight);
		check("Scene info in the pause menu opens the info page", text > 0 && highlight == 0);
	}
	return info &&
		check_drawn_text(run, SCREENS_LIST_TOP, SCREENS_PAGE_ROWS, licence_row, "the info page shows the licence") &&
		press(run, INPUT_GAMEPAD_B, NULL) &&
		check_row_highlighted(run, SCREENS_MENU_INFO, first_background_argb,
			"B on the info page goes back to the pause menu") &&
		press(run, INPUT_GAMEPAD_B, NULL);
}

// Open another scene: B in the browser returns to the same flight; then A on the second Scene loads it, and its
// pixels from its Start camera match. False if a frame couldn't be begun.
static bool run_switch(Run *run, const ExpectedPixels *second)
{
	uint32_t flown = 0;
	if (!fly_away(run, &flown) || !pause_and_choose(run, SCREENS_MENU_OPEN, NULL) ||
		!check_row_highlighted(run, 0, SCREENS_BACKGROUND_ARGB,
			"Open another scene in the pause menu goes to the browser") ||
		!press(run, INPUT_GAMEPAD_B, NULL) ||
		!check_same_flight(run, flown, "B in the browser goes back to the same flight, the camera unchanged"))
		return false;
	ScreensEvents events;
	if (!pause_and_choose(run, SCREENS_MENU_OPEN, NULL) || !choose_and_load(run, SECOND_ENTRY, &events))
		return false;
	check_loaded(run, &events, SECOND_ENTRY, "A in the browser after Open another scene loads the Scene chosen");
	return check_flight_pixels(run, second, "after switching Scenes, from the Start camera: ") &&
		pause_and_choose(run, SCREENS_MENU_INFO, NULL) &&
		check_drawn_text(run, SCREENS_LIST_TOP, SCREENS_PAGE_ROWS, attribution_row,
			"the info page wraps a long attribution, characters the font lacks as \"?\"") &&
		press(run, INPUT_GAMEPAD_B, NULL) && press(run, INPUT_GAMEPAD_B, NULL);
}

// Draws a frame of the browser after a failed load, and checks the message's words begin with opening and hold
// holding (if not NULL), and that it's drawn under the list. False if the frame couldn't be begun.
static bool check_failure_shown(Run *run, const ScreensEvents *events, const char *opening, const char *holding,
	const char *name)
{
	char message[SCREENS_FAILURE_BYTES];
	screens_message(&run->screens, message, sizeof message);
	xsdk_log_write("splat: the browser says: %s", message);
	char words[256];
	snprintf(words, sizeof words, "%s: the browser says \"%s...\"%s%s", name, opening, holding ? " and " : "",
		holding ? holding : "");
	check(words, events->failed && strncmp(message, opening, strlen(opening)) == 0 &&
			(!holding || strstr(message, holding) != NULL));
	if (!draw_open_frame(run, 0, 0, false, NULL))
		return false;
	char drawn[160];
	snprintf(drawn, sizeof drawn, "%s: the browser shows why under the list", name);
	const bool looked = check_text_row(run->address, SCREENS_DETAIL_TOP + SCREENS_ROW / 2, SCREENS_BACKGROUND_ARGB,
		SCREENS_WARNING_ARGB, drawn);
	xsdk_present_end();
	return looked;
}

// A broken Scene file from the second Scene's flight: the browser says why, and B returns to the flight, the second
// Scene still loaded. False if a frame couldn't be begun.
static bool run_broken(Run *run, const ExpectedPixels *second)
{
	ScreensEvents events;
	if (!pause_and_choose(run, SCREENS_MENU_OPEN, NULL) || !choose_and_load(run, BROKEN_ENTRY, &events) ||
		!check_failure_shown(run, &events, "truncated.xsplat couldn't be opened: it's cut short", NULL,
			"A on a broken Scene file") ||
		!press(run, INPUT_GAMEPAD_B, NULL))
		return false;
	return check_flight_pixels(
		run, second, "B after a broken Scene file, the Scene flown kept, from the Start camera: ");
}

// From the browser, the second Scene, then the big one under a cap that holds it alone but not with the second: the
// second is dropped to make room, and the big one loads; then the second again. False if a frame couldn't be begun.
static bool run_drop_and_load(Run *run)
{
	ScreensEvents events;
	if (!choose_and_load(run, BIG_ENTRY, &events))
		return false;
	const uint32_t big = core_memory_in_use();
	if (!pause_and_choose(run, SCREENS_MENU_OPEN, NULL) || !choose_and_load(run, SECOND_ENTRY, &events) ||
		!pause_and_choose(run, SCREENS_MENU_OPEN, NULL))
		return false;
	xsdk_log_write("splat: the memory cap set at %u bytes, what the big Scene takes alone; the Scene flown takes %u",
		(unsigned)big, (unsigned)core_memory_in_use());
	core_cap_memory(big);
	const bool ran = choose_and_load(run, BIG_ENTRY, &events);
	core_cap_memory(0);
	if (!ran)
		return false;
	check_loaded(run, &events, BIG_ENTRY, "a Scene memory can hold only alone loads, the Scene flown dropped for it");
	if (!pause_and_choose(run, SCREENS_MENU_INFO, NULL) ||
		!check_drawn_text(run, SCREENS_LIST_TOP, SCREENS_PAGE_ROWS, no_licence_row,
			"the info page says \"No licence given\" for a Scene with none") ||
		!press(run, INPUT_GAMEPAD_B, NULL) || !press(run, INPUT_GAMEPAD_B, NULL))
		return false;
	// The swaps start on the second Scene, as they end on it.
	return pause_and_choose(run, SCREENS_MENU_OPEN, NULL) && choose_and_load(run, SECOND_ENTRY, &events);
}

// A load that memory can't hold even alone, the cap set just past what the Scene flown takes: the Scene flown is
// dropped to make room, the load fails again, and the browser says both. Then a drop that makes room. False if a frame
// couldn't be begun.
static bool run_memory(Run *run)
{
	const uint32_t in_use = core_memory_in_use();
	xsdk_log_write("splat: the memory cap set at %u bytes, 1 past what the Scene flown takes", (unsigned)in_use + 1);
	core_cap_memory(in_use + 1);
	ScreensEvents events;
	bool ran = pause_and_choose(run, SCREENS_MENU_OPEN, NULL) && choose_and_load(run, BIG_ENTRY, &events);
	core_cap_memory(0);
	if (!ran ||
		!check_failure_shown(run, &events, "Many.xsplat couldn't be opened: there isn't the memory for it",
			"Overlap.XSPLAT was closed to make room for it", "A on a Scene memory can't hold"))
		return false;
	check("a load that failed for memory after dropping the Scene flown leaves none", !screens_scene(&run->screens));
	return run_drop_and_load(run);
}

// The memory a leak would show in: the heap's bytes in use, and the title's physical pages, which hold GPU memory.
typedef struct {
	uint32_t heap_bytes;
	uint32_t physical_pages;
} MemoryInUse;

static bool measure_memory(MemoryInUse *memory)
{
	const struct mallinfo heap = mallinfo();
	MM_QUERY_STATISTICS_RESULT statistics = { .size = sizeof statistics };
	const NTSTATUS status = MmQueryStatistics(&statistics);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: MmQueryStatistics failed: 0x%08X", (unsigned)status);
		return false;
	}
	*memory = (MemoryInUse){ .heap_bytes = (uint32_t)heap.uordblks, .physical_pages = statistics.title.physical_pages };
	return true;
}

// Swaps between the two Scenes SWAPS times through the pause menu and the browser, ending on the Scene it started
// on, and checks the heap and the GPU's memory are where they started. False if a frame couldn't be begun.
static bool run_swaps(Run *run)
{
	MemoryInUse before;
	MemoryInUse after;
	if (!measure_memory(&before))
		return false;
	for (uint32_t i = 0; i < SWAPS; i++) {
		ScreensEvents events;
		const uint32_t entry = i % 2 ? SECOND_ENTRY : FIRST_ENTRY;
		if (!pause_and_choose(run, SCREENS_MENU_OPEN, NULL) || !choose_and_load(run, entry, &events))
			return false;
		if (!events.loaded) {
			check("each Scene swap loaded", false);
			return false;
		}
	}
	if (!measure_memory(&after))
		return false;
	xsdk_log_write("splat: after %u Scene swaps the heap held %u bytes, before %u; the title's physical pages %u, "
				   "before %u",
		(unsigned)SWAPS, (unsigned)after.heap_bytes, (unsigned)before.heap_bytes, (unsigned)after.physical_pages,
		(unsigned)before.physical_pages);
	check("Scene swaps leave the heap where it was", after.heap_bytes == before.heap_bytes);
	check("Scene swaps leave the GPU's memory where it was", after.physical_pages == before.physical_pages);
	return true;
}

// The scenes/ folder's part: the list, moving through it, loading, the pause menu, switching Scenes, swapping them
// many times, then Quit. False if a frame couldn't be begun or a file read.
static bool run_scenes(Run *run)
{
	uint8_t *first_data = NULL;
	uint8_t *second_data = NULL;
	ExpectedPixels first;
	ExpectedPixels second;
	bool ran = read_pixels(first_pixels, &first_data, &first) && read_pixels(second_pixels, &second_data, &second);
	ran = ran && tick(run, 0, 0, NULL) && tick(run, 0, 0, NULL);
	if (ran)
		check_order(run);
	ran = ran && run_detail(run) && run_moves(run) && run_load(run, &first) && run_credit(run) &&
		run_overlay(run) && run_pause(run, &first) && run_switch(run, &second) && run_broken(run, &second) &&
		run_memory(run) && run_swaps(run);
	ScreensEvents events = { 0 };
	if (ran && (ran = pause_and_choose(run, SCREENS_MENU_QUIT, &events)))
		check("Quit in the pause menu ends the screens", events.ended);
	free(first_data);
	free(second_data);
	return ran;
}

// The screens opened with the settings file holding contents: one_splat loaded, the overlay should draw rows of text
// in its corner. Then Quit. False if a frame couldn't be begun or the file written.
static bool run_settings_start(Run *run, const Core *core, const char *contents, uint32_t rows, const char *name)
{
	if (!NT_SUCCESS(files_write(settings_file, contents, (uint32_t)strlen(contents))))
		return false;
	ScreensEvents events = { 0 };
	bool ran = NT_SUCCESS(screens_open(&run->screens, core, scenes_folder, settings_file, &run->perf)) &&
		tick(run, 0, 0, NULL) && tick(run, 0, 0, NULL) && choose_and_load(run, FIRST_ENTRY, &events);
	if (ran && events.loaded)
		ran = tick(run, 0, 0, NULL) && tick(run, 0, 0, NULL) && check_overlay(run, rows, name) &&
			pause_and_choose(run, SCREENS_MENU_QUIT, &events);
	else if (ran)
		check(name, false);
	screens_close(&run->screens);
	return ran;
}

bool screens_run(const Core *core)
{
	// Static: the Screens hold the Scene's state.
	static Run run;
	xsdk_log_write("splat: a screens run, scripted, with a clock stepped %.4f s a frame", frame_seconds);
	if (!NT_SUCCESS(perf_open(&run.perf, 0, 0, false)) || !NT_SUCCESS(files_delete(settings_file))) {
		perf_close(&run.perf);
		return false;
	}
	bool ran = run_no_scenes(&run, core, "screens_missing", "There's no Scenes folder at") &&
		NT_SUCCESS(files_make_folder("screens_empty")) &&
		run_no_scenes(&run, core, "screens_empty", "There are no Scene files in");
	if (ran) {
		ran = NT_SUCCESS(screens_open(&run.screens, core, scenes_folder, settings_file, &run.perf)) &&
			run_scenes(&run);
		const SortCounts sorts = screens_close(&run.screens);
		check("every teardown stopped the sort's workers", !sorts.stuck);
		check("no instance buffer was rewritten while a queued draw might read it", sorts.overlapped == 0);
	}
	ran = ran &&
		run_settings_start(&run, core, "overlay: loud\n", 0,
			"a settings file holding an unknown level starts the overlay off") &&
		run_settings_start(&run, core, "overlay: all\n", SCREENS_OVERLAY_ROWS,
			"a settings file holding everything starts the overlay at everything");
	perf_close(&run.perf);
	return ran;
}
