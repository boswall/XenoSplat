#include "screens_run.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "checks.h"
#include "files.h"
#include "pixels.h"
#include "screens.h"
#include "xsdk/gpu.h"
#include "xsdk/log.h"
#include "xsdk/present.h"

enum {
	BEGIN_TIMEOUT_MS = 5000,
	SCREENS_TXT_BYTES = 1024,
	// Frames the script flies forward before pressing Start.
	FLY_FRAMES = 30,
	FULL_STICK = 32767,
};

// The clock the script steps: a 60 Hz frame each frame.
static const double frame_seconds = 1.0 / 60.0;

// The Scenes folder's Scene files, in the order the browser should list them: case ignored, so "Many" comes after
// "grid" and "Overlap" after "one_splat", where comparing bytes would put both capitals first.
static const char *const scenes_folder = "scenes";
static const char *const scenes_order[] = { "grid.xsplat", "Many.xsplat", "one_splat.xsplat", "Overlap.XSPLAT" };
enum { SCENES_COUNT = sizeof scenes_order / sizeof scenes_order[0] };
// The entry the script loads, and its expected-pixels file, rendered from its Start camera.
enum { LOADED_ENTRY = 2 };
static const char *const loaded_pixels = "scenes/one_splat.pixels";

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
	const NTSTATUS status = xsdk_present_begin(&run->address, BEGIN_TIMEOUT_MS);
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
	screens_open(&run->screens, core, folder);
	char name[160];
	// The first frame shows eDRAM as it was; the next is the browser's.
	bool ran = tick(run, 0, 0, NULL) && draw_open_frame(run, 0, 0, false, NULL);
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

// Draws a frame and checks, by its pixels, that the browser highlights the list's entry: its row holds the highlight's
// colour. False if the frame couldn't be begun or read.
static bool check_highlight(Run *run, uint32_t entry, const char *name)
{
	if (!draw_open_frame(run, 0, 0, false, NULL))
		return false;
	const uint32_t y = SCREENS_LIST_TOP + entry * SCREENS_ROW + SCREENS_ROW / 2;
	const bool looked = check_text_row(run->address, y, SCREENS_BACKGROUND_ARGB, SCREENS_HIGHLIGHT_ARGB, name);
	xsdk_present_end();
	return looked;
}

// Moves through the list: the D-pad and the left stick an entry each, the shoulders a page, stopping at the ends; and
// leaves LOADED_ENTRY highlighted. False if a frame couldn't be begun.
static bool run_moves(Run *run)
{
	if (!check_highlight(run, 0, "the browser highlights its first entry"))
		return false;
	if (!press(run, INPUT_GAMEPAD_DPAD_DOWN, NULL) || !tick(run, 0, -FULL_STICK, NULL) || !tick(run, 0, 0, NULL) ||
		!check_highlight(run, 2, "the D-pad and the left stick each move one entry"))
		return false;
	// The list is shorter than a page, so a page's move stops at its end; this can't tell a page from the end.
	if (!press(run, INPUT_GAMEPAD_RIGHT_SHOULDER, NULL) ||
		!check_highlight(run, SCENES_COUNT - 1, "a shoulder button moves a page, stopping at the list's end"))
		return false;
	if (!press(run, INPUT_GAMEPAD_LEFT_SHOULDER, NULL) ||
		!check_highlight(run, 0, "the other shoulder button moves a page back, stopping at the list's start"))
		return false;
	for (uint32_t i = 0; i < LOADED_ENTRY; i++)
		if (!press(run, INPUT_GAMEPAD_DPAD_DOWN, NULL))
			return false;
	return true;
}

// A on the highlighted entry, a flight away from the Start camera, then Start: checks the Scene loaded and its pixels
// from the Start camera against its expected-pixels file. False if a frame couldn't be begun or the file read.
static bool run_load(Run *run)
{
	uint8_t *data = NULL;
	uint32_t bytes = 0;
	NTSTATUS status = files_read(loaded_pixels, PIXELS_MAX_BYTES, &data, &bytes);
	ExpectedPixels expected;
	char reason[PIXELS_REASON_BYTES];
	if (!NT_SUCCESS(status) || !pixels_parse(data, bytes, &expected, reason)) {
		xsdk_log_write("splat: %s can't be used: %s: 0x%08X", loaded_pixels,
			NT_SUCCESS(status) ? reason : files_read_failure(status),
			(unsigned)(NT_SUCCESS(status) ? CORE_FILE_CORRUPT : status));
		check("the expected-pixels file for the Scene the browser loads was read", false);
		free(data);
		return false;
	}
	ScreensEvents events;
	bool ran = press(run, INPUT_GAMEPAD_A, &events);
	const CoreScene *const scene = screens_scene(&run->screens);
	char path[SCREENS_PATH_BYTES];
	snprintf(path, sizeof path, "%s/%s", scenes_folder, scenes_order[LOADED_ENTRY]);
	if (ran) {
		xsdk_log_write("splat: A loaded %s", scene ? scene->name : "nothing");
		check("A in the browser loads the highlighted Scene", events.loaded && scene && strcmp(scene->name, path) == 0);
	}
	for (uint32_t i = 0; ran && i < FLY_FRAMES; i++)
		ran = tick(run, 0, FULL_STICK, NULL);
	if (ran && scene && (ran = draw_open_frame(run, INPUT_GAMEPAD_START, 0, true, NULL))) {
		ran = check_pixels(&expected, path, run->address, "the browser's A, then Start: ");
		xsdk_present_end();
	}
	free(data);
	return ran && tick(run, 0, 0, NULL);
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
	screens_open(&run.screens, core, scenes_folder);
	bool ran = tick(&run, 0, 0, NULL) && tick(&run, 0, 0, NULL);
	if (ran) {
		check_order(&run);
		ran = run_moves(&run) && run_load(&run);
	}
	ScreensEvents events = { 0 };
	if (ran && (ran = press(&run, INPUT_GAMEPAD_B, NULL) && press(&run, INPUT_GAMEPAD_BACK, &events)))
		check("B in flight goes back to the browser, and Back there ends the screens", events.ended);
	const SortCounts sorts = screens_close(&run.screens);
	check("every teardown stopped the sort's workers", !sorts.stuck);
	check("no instance buffer was rewritten while a queued draw might read it", sorts.overlapped == 0);
	return ran;
}
