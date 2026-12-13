#include "screens.h"

#include <stdio.h>
#include <string.h>

#include "wrap.h"
#include "xsdk/gpu.h"
#include "xsdk/log.h"
#include "xsdk/text.h"

enum {
	// The browser's rows: the heading, a gap, the list, then the hint at the bottom of the safe area.
	HEADING_TOP = SCREENS_SAFE_TOP,
	HINT_TOP = SCREENS_SAFE_BOTTOM - SCREENS_ROW,
	LIST_ROWS = (HINT_TOP - SCREENS_ROW - SCREENS_LIST_TOP) / SCREENS_ROW,
	// The cells a row holds at the browser's size, and the two the highlight's marker takes before each name.
	COLUMNS = (SCREENS_SAFE_RIGHT - SCREENS_SAFE_LEFT) / (XSDK_TEXT_CELL_WIDTH * SCREENS_SCALE),
	MARKER_COLUMNS = 2,
	// A message wrapped to the row's cells.
	MESSAGE_BYTES = 512,
	// A stick past this, of its 32767, moves through the list as the D-pad does.
	STICK_STEP = 16384,
};

// Holding a direction moves once, then again after the first delay, then at the repeat's pace, seconds.
static const double first_repeat = 0.4;
static const double repeat = 0.08;
// A frame's time step is capped, so that a stall doesn't throw the camera far.
static const double max_step = 0.1;

static const char heading[] = "XenoSplat " XENOSPLAT_VERSION;

void screens_open(Screens *screens, const Core *core, const char *folder)
{
	memset(screens, 0, sizeof *screens);
	screens->core = core;
	// eDRAM holds whatever it held until the first resolve, so the first frame draws nothing over it.
	screens->cleared_argb = SCREENS_BACKGROUND_ARGB ^ 1;
	snprintf(screens->folder, sizeof screens->folder, "%s", folder);
}

// Lists the Scenes folder again and highlights its first entry, as each entry to the browser does.
static void enter_browser(Screens *screens)
{
	files_list_free(&screens->list);
	const NTSTATUS status = files_list(screens->folder, ".xsplat", &screens->list);
	screens->list_status = status;
	if (!NT_SUCCESS(status) && status != STATUS_OBJECT_PATH_NOT_FOUND)
		xsdk_log_write("splat: the Scenes folder %s couldn't be listed: 0x%08X", screens->folder, (unsigned)status);
	screens->highlighted = 0;
	screens->first_shown = 0;
	screens->held_step = 0;
	screens->screen = SCREEN_BROWSER;
}

// The step the pad asks for: -1 or 1 entries for the D-pad or the left stick (up is -1), -LIST_ROWS or LIST_ROWS for a
// shoulder button, 0 for none.
static int32_t step_held(const INPUT_GAMEPAD *pad)
{
	if (pad->buttons & INPUT_GAMEPAD_LEFT_SHOULDER)
		return -LIST_ROWS;
	if (pad->buttons & INPUT_GAMEPAD_RIGHT_SHOULDER)
		return LIST_ROWS;
	if (pad->buttons & INPUT_GAMEPAD_DPAD_UP || pad->thumb_ly > STICK_STEP)
		return -1;
	if (pad->buttons & INPUT_GAMEPAD_DPAD_DOWN || pad->thumb_ly < -STICK_STEP)
		return 1;
	return 0;
}

// Moves the highlight by step entries, stopping at either end, and scrolls the list to keep it shown.
static void move(Screens *screens, int32_t step)
{
	const int32_t count = (int32_t)screens->list.count;
	if (count == 0)
		return;
	int32_t at = (int32_t)screens->highlighted + step;
	at = at < 0 ? 0 : at >= count ? count - 1 : at;
	screens->highlighted = (uint32_t)at;
	if (screens->highlighted < screens->first_shown)
		screens->first_shown = screens->highlighted;
	else if (screens->highlighted >= screens->first_shown + LIST_ROWS)
		screens->first_shown = screens->highlighted - LIST_ROWS + 1;
}

// Loads the Scene file at entry, tearing down the Scene loaded first, and flies from its Start camera. False, with the
// failure logged, if it can't be loaded. Tearing down first is for now: ticket 05 keeps the Scene being flown until
// the new one has loaded (spec, "Viewer screens").
static bool load(Screens *screens, uint32_t entry)
{
	char path[SCREENS_PATH_BYTES];
	snprintf(path, sizeof path, "%s/%s", screens->folder, screens->list.names[entry]);
	sort_counts_add(&screens->sorts, core_unload(&screens->scene));
	char error[CORE_ERROR_BYTES];
	if (!core_load(&screens->scene, path, error)) {
		xsdk_log_write("splat: %s", error);
		return false;
	}
	Camera start;
	core_start_camera(&screens->scene, &start);
	flight_begin(&screens->flight, &start, screens->scene.speed);
	screens->screen = SCREEN_FLYING;
	return true;
}

static ScreensEvents update_browser(Screens *screens, const INPUT_GAMEPAD *pad, uint16_t pressed, double now)
{
	ScreensEvents events = { 0 };
#ifndef VIEWER_BREAK_BACK
	if (pressed & INPUT_GAMEPAD_BACK) {
		events.ended = true;
		return events;
	}
#endif
	if (pressed & INPUT_GAMEPAD_B && screens->scene.loaded) {
		screens->screen = SCREEN_FLYING;
		return events;
	}
	if (pressed & INPUT_GAMEPAD_A && screens->list.count) {
#ifdef VIEWER_BREAK_SELECT
		// Broken on purpose: A loads the entry after the one highlighted.
		const uint32_t entry = (screens->highlighted + 1) % screens->list.count;
#else
		const uint32_t entry = screens->highlighted;
#endif
		events.loaded = load(screens, entry);
		return events;
	}
	const int32_t step = step_held(pad);
	if (step != screens->held_step) {
		screens->held_step = step;
		screens->next_repeat = now + first_repeat;
		move(screens, step);
	} else if (step && now >= screens->next_repeat) {
		screens->next_repeat += repeat;
		if (screens->next_repeat < now)
			screens->next_repeat = now + repeat;
		move(screens, step);
	}
	return events;
}

static void update_flying(Screens *screens, const INPUT_GAMEPAD *pad, uint16_t pressed, float step)
{
	// Until the pause menu comes, B goes back to the browser, from which Back ends the screens.
	if (pressed & INPUT_GAMEPAD_B) {
		enter_browser(screens);
		return;
	}
	flight_update(&screens->flight, pad, step);
}

ScreensEvents screens_update(Screens *screens, const ScreensInput *input)
{
	if (!screens->started) {
		screens->started = true;
		screens->last_seconds = input->seconds;
		// A button held as the screens open doesn't count as pressed.
		screens->last_buttons = input->pad.buttons;
		enter_browser(screens);
	}
	const uint16_t pressed = input->pad.buttons & ~screens->last_buttons;
	screens->last_buttons = input->pad.buttons;
	double step = input->seconds - screens->last_seconds;
	screens->last_seconds = input->seconds;
	step = step < 0.0 ? 0.0 : step > max_step ? max_step : step;
	ScreensEvents events = { 0 };
	if (screens->screen == SCREEN_BROWSER)
		events = update_browser(screens, &input->pad, pressed, input->seconds);
	else
		update_flying(screens, &input->pad, pressed, (float)step);
	if (screens->screen == SCREEN_FLYING) {
		flight_camera(&screens->flight, &screens->camera);
		// Pitch stops short of straight up and down, so the camera can always be drawn from; if it couldn't, the last
		// constants stay.
		float constants[CAMERA_CONSTANT_GROUPS * 4];
		if (camera_constants(&screens->camera, constants))
			memcpy(screens->constants, constants, sizeof constants);
	}
	return events;
}

void screens_message(const Screens *screens, char *text, size_t bytes)
{
	text[0] = '\0';
	if (screens->list.count)
		return;
	char where[FILES_NAME_BYTES + 64];
	files_where(screens->folder, where, sizeof where);
	const NTSTATUS status = screens->list_status;
	if (status == STATUS_OBJECT_PATH_NOT_FOUND)
		snprintf(text, bytes, "There's no Scenes folder at %s. Make it, put .xsplat Scene files in it, then start "
							  "XenoSplat again.", where);
	else if (!NT_SUCCESS(status))
		snprintf(text, bytes, "The Scenes folder at %s couldn't be read (0x%08X).", where, (unsigned)status);
	else
		snprintf(text, bytes, "There are no Scene files in %s. Put .xsplat Scene files in it, then start XenoSplat "
							  "again.", where);
}

// The message for a missing, unreadable or empty Scenes folder: where the title looked, and what to do.
static void draw_message(const Screens *screens)
{
	char text[MESSAGE_BYTES];
	screens_message(screens, text, sizeof text);
	char lines[MESSAGE_BYTES + MESSAGE_BYTES / COLUMNS + 1];
	wrap(text, COLUMNS, lines, sizeof lines);
#ifdef VIEWER_BREAK_MESSAGE
	// Broken on purpose: the message in the background's colour, which the check should see as no text.
	xsdk_text_draw(SCREENS_SAFE_LEFT, SCREENS_LIST_TOP, SCREENS_SCALE, SCREENS_BACKGROUND_ARGB, lines);
#else
	xsdk_text_draw(SCREENS_SAFE_LEFT, SCREENS_LIST_TOP, SCREENS_SCALE, SCREENS_TEXT_ARGB, lines);
#endif
}

// One entry's row: a marker if it's highlighted, and its name, cut short with "..." if it doesn't fit.
static void draw_entry(const Screens *screens, uint32_t entry, int32_t y)
{
	const bool highlighted = entry == screens->highlighted;
	const char *const name = screens->list.names[entry];
	const size_t room = COLUMNS - MARKER_COLUMNS;
	char row[COLUMNS + 1];
	if (strlen(name) <= room)
		snprintf(row, sizeof row, "%s%s", highlighted ? "> " : "  ", name);
	else
		snprintf(row, sizeof row, "%s%.*s...", highlighted ? "> " : "  ", (int)(room - 3), name);
	xsdk_text_draw(SCREENS_SAFE_LEFT, y, SCREENS_SCALE, highlighted ? SCREENS_HIGHLIGHT_ARGB : SCREENS_TEXT_ARGB, row);
}

static void draw_browser(const Screens *screens)
{
	xsdk_gpu_set_target(CORE_FRAME_WIDTH, CORE_FRAME_HEIGHT);
	xsdk_text_draw(SCREENS_SAFE_LEFT, HEADING_TOP, SCREENS_SCALE, SCREENS_TEXT_ARGB, heading);
	if (!screens->list.count) {
		draw_message(screens);
		xsdk_text_draw(SCREENS_SAFE_LEFT, HINT_TOP, SCREENS_SCALE, SCREENS_HINT_ARGB, "Back quit");
		return;
	}
	for (uint32_t row = 0; row < LIST_ROWS && screens->first_shown + row < screens->list.count; row++)
		draw_entry(screens, screens->first_shown + row, SCREENS_LIST_TOP + (int32_t)row * SCREENS_ROW);
	xsdk_text_draw(SCREENS_SAFE_LEFT, HINT_TOP, SCREENS_SCALE, SCREENS_HINT_ARGB,
		screens->scene.loaded ? "A open   B back to the Scene   Back quit" : "A open   Back quit");
}

void screens_draw(Screens *screens, bool exact)
{
	// The frame's eDRAM was cleared for the screen shown last frame. Drawing another screen over that would show it on
	// the wrong background for a frame, so this frame stays that colour alone.
	const uint32_t background = screens->screen == SCREEN_FLYING ? screens->scene.background_argb :
																	SCREENS_BACKGROUND_ARGB;
	if (background != screens->cleared_argb) {
		xsdk_gpu_set_target(CORE_FRAME_WIDTH, CORE_FRAME_HEIGHT);
		screens->cleared_argb = background;
		return;
	}
	if (screens->screen == SCREEN_BROWSER) {
		draw_browser(screens);
		return;
	}
	SortTaken taken;
	core_draw(screens->core, &screens->scene, &screens->camera, screens->constants, exact, &taken);
}

uint32_t screens_background(const Screens *screens)
{
	return screens->cleared_argb;
}

SortCounts screens_close(Screens *screens)
{
	sort_counts_add(&screens->sorts, core_unload(&screens->scene));
	files_list_free(&screens->list);
	return screens->sorts;
}

const FilesList *screens_list(const Screens *screens)
{
	return &screens->list;
}

const CoreScene *screens_scene(const Screens *screens)
{
	return screens->scene.loaded ? &screens->scene : NULL;
}
