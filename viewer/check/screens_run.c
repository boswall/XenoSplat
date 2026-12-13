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

enum {
	SCREENS_TXT_BYTES = 1024,
	// Frames the script flies forward to move the camera from where it was.
	FLY_FRAMES = 30,
	FULL_STICK = 32767,
	// Scene swaps the leak check makes between measuring memory.
	SWAPS = 10,
};

// The clock the script steps: a 60 Hz frame each frame.
static const double frame_seconds = 1.0 / 60.0;

// The Scenes folder's Scene files, in the order the browser should list them: case ignored, so "Many" comes after
// "grid" and "Overlap" after "one_splat", where comparing bytes would put both capitals first.
static const char *const scenes_folder = "scenes";
static const char *const scenes_order[] = { "grid.xsplat", "Many.xsplat", "one_splat.xsplat", "Overlap.XSPLAT" };
enum { SCENES_COUNT = sizeof scenes_order / sizeof scenes_order[0] };
// The entries the script loads, and their expected-pixels files, rendered from their Start cameras.
enum { FIRST_ENTRY = 2, SECOND_ENTRY = 3 };
static const char *const first_pixels = "scenes/one_splat.pixels";
static const char *const second_pixels = "scenes/Overlap.pixels";
// The first Scene's background, which the pause menu's backdrop dims to the same black.
static const uint32_t first_background_argb = 0xFF000000;

typedef struct {
	Screens screens;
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
	screens_draw(&run->screens, exact);
	xsdk_gpu_resolve(run->address, CORE_FRAME_WIDTH, CORE_FRAME_HEIGHT, screens_background(&run->screens));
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
	bool ran = NT_SUCCESS(screens_open(&run->screens, core, folder)) && tick(run, 0, 0, NULL) &&
		draw_open_frame(run, 0, 0, false, NULL);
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

// Presses down count times, then A, giving A's events: in the browser or the pause menu, which each open with their
// first entry highlighted, this chooses entry count.
static bool choose(Run *run, uint32_t count, ScreensEvents *events)
{
	for (uint32_t i = 0; i < count; i++)
		if (!press(run, INPUT_GAMEPAD_DPAD_DOWN, NULL))
			return false;
	return press(run, INPUT_GAMEPAD_A, events);
}

// From flying: Start, then the menu's entry, giving A's events.
static bool pause_and_choose(Run *run, ScreensMenuEntry entry, ScreensEvents *events)
{
	return press(run, INPUT_GAMEPAD_START, NULL) && choose(run, entry, events);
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

// A on the first Scene: checks it loaded and its pixels from the Start camera. False if a frame couldn't be begun.
static bool run_load(Run *run, const ExpectedPixels *first)
{
	ScreensEvents events;
	if (!choose(run, FIRST_ENTRY, &events))
		return false;
	check_loaded(run, &events, FIRST_ENTRY, "A in the browser loads the highlighted Scene");
	return check_flight_pixels(run, first, "A in the browser, from the Start camera: ");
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
	return info && press(run, INPUT_GAMEPAD_B, NULL) &&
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
	if (!pause_and_choose(run, SCREENS_MENU_OPEN, NULL) || !choose(run, SECOND_ENTRY, &events))
		return false;
	check_loaded(run, &events, SECOND_ENTRY, "A in the browser after Open another scene loads the Scene chosen");
	return check_flight_pixels(run, second, "after switching Scenes, from the Start camera: ");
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
		if (!pause_and_choose(run, SCREENS_MENU_OPEN, NULL) || !choose(run, entry, &events) || !tick(run, 0, 0, NULL))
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
	ran = ran && run_moves(run) && run_load(run, &first) && run_pause(run, &first) && run_switch(run, &second) &&
		run_swaps(run);
	ScreensEvents events = { 0 };
	if (ran && (ran = pause_and_choose(run, SCREENS_MENU_QUIT, &events)))
		check("Quit in the pause menu ends the screens", events.ended);
	free(first_data);
	free(second_data);
	return ran;
}

bool screens_run(const Core *core)
{
	// Static: the Screens hold the Scene's state.
	static Run run;
	xsdk_log_write("splat: a screens run, scripted, with a clock stepped %.4f s a frame", frame_seconds);
	if (!run_no_scenes(&run, core, "screens_missing", "There's no Scenes folder at"))
		return false;
	if (!NT_SUCCESS(files_make_folder("screens_empty")) ||
		!run_no_scenes(&run, core, "screens_empty", "There are no Scene files in"))
		return false;
	bool ran = NT_SUCCESS(screens_open(&run.screens, core, scenes_folder)) && run_scenes(&run);
	const SortCounts sorts = screens_close(&run.screens);
	check("every teardown stopped the sort's workers", !sorts.stuck);
	check("no instance buffer was rewritten while a queued draw might read it", sorts.overlapped == 0);
	return ran;
}
