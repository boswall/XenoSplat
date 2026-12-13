#include "screens.h"

#include <stdio.h>
#include <string.h>

#include "build_info.h"
#include "glyphs.h"
#include "wrap.h"
#include "xsdk/gpu.h"
#include "xsdk/log.h"
#include "xsdk/text.h"

enum {
	// The browser's rows: the heading, a gap, the list, then the hint at the bottom of the safe area.
	HEADING_TOP = SCREENS_SAFE_TOP,
	HINT_TOP = SCREENS_SAFE_BOTTOM - SCREENS_ROW,
	LIST_ROWS = (SCREENS_DETAIL_TOP - SCREENS_ROW - SCREENS_LIST_TOP) / SCREENS_ROW,
	// The loading screen's progress bar: a full block a cell.
	BAR_CELLS = 50,
	// The cells a row holds at the browser's size, and the two the highlight's marker takes before each name.
	COLUMNS = SCREENS_COLUMNS,
	MARKER_COLUMNS = 2,
	// A message wrapped to the row's cells.
	MESSAGE_BYTES = 640,
	// A stick past this, of its 32767, moves through the list as the D-pad does.
	STICK_STEP = 16384,
};

_Static_assert(SCREENS_COLUMNS == (SCREENS_SAFE_RIGHT - SCREENS_SAFE_LEFT) / (XSDK_TEXT_CELL_WIDTH * SCREENS_SCALE),
	"a row's cells are the safe area's width in the font's cells at the screens' size");

// Holding a direction moves once, then again after the first delay, then at the repeat's pace, seconds.
static const double first_repeat = 0.4;
static const double repeat = 0.08;
// A frame's time step is capped, so that a stall doesn't throw the camera far.
static const double max_step = 0.1;

static const char heading[] = "XenoSplat " XENOSPLAT_VERSION;
// U+2588 FULL BLOCK, which the font has.
static const char full_block[] = "\xE2\x96\x88";
// U+00B7 MIDDLE DOT, between the credit's parts.
static const char middle_dot[] = " \xC2\xB7 ";
static const char no_licence[] = "No licence given";
// The credit shows fully this long after a load, then fades out over the rest of SCREENS_CREDIT_SECONDS.
static const double credit_full = 4.0;
// How often the Stats overlay's figures change, in seconds: slowly enough to read.
static const double overlay_seconds = 0.5;

// The info page's fields, in the order it shows them, each its Scene info key and label.
static const struct {
	const char *key;
	const char *label;
} info_fields[] = {
	{ "title", "Title" },
	{ "author", "Author" },
	{ "source", "Source" },
	{ "licence", "Licence" },
	{ "attribution", "Attribution" },
	{ "changes", "Changes" },
	{ "converted", "Converted" },
	{ "converter", "Converter" },
	{ "source_file", "Source file" },
};

// The pause menu's entries as it shows them, in ScreensMenuEntry's order.
static const char *const menu_names[SCREENS_MENU_ENTRIES] = {
	"Resume",
	"Scene info",
	"Open another scene",
	"Back to the Start camera",
	"Quit",
};

NTSTATUS screens_open(Screens *screens, const Core *core, const char *folder, const char *settings, Perf *perf)
{
	memset(screens, 0, sizeof *screens);
	screens->core = core;
	screens->perf = perf;
	snprintf(screens->settings, sizeof screens->settings, "%s", settings);
#ifdef VIEWER_BREAK_FORGET
	// Broken on purpose: the settings file isn't read, so the overlay always starts off.
	screens->overlay = SETTINGS_OVERLAY_OFF;
#else
	screens->overlay = settings_read(settings);
#endif
	// eDRAM holds whatever it held until the first resolve, so the first frame draws nothing over it.
	screens->cleared_argb = SCREENS_BACKGROUND_ARGB ^ 1;
	snprintf(screens->folder, sizeof screens->folder, "%s", folder);
	return backdrop_open(&screens->backdrop);
}

// The Scene flown's slot, loaded or not, and the free slot a load goes into.
static CoreScene *flown_slot(Screens *screens)
{
	return &screens->scenes[screens->flown];
}

static CoreScene *free_slot(Screens *screens)
{
	return &screens->scenes[!screens->flown];
}

// Tears a Scene down, counting what its sorts did.
static void unload(Screens *screens, CoreScene *scene)
{
	sort_counts_add(&screens->sorts, core_unload(scene));
}

// The name past the last '/'.
static const char *file_name(const char *path)
{
	const char *const slash = strrchr(path, '/');
	return slash ? slash + 1 : path;
}

// A count with a comma every three digits, as 321,576.
static void with_commas(uint64_t number, char *text, size_t bytes)
{
	char digits[24];
	const int length = snprintf(digits, sizeof digits, "%llu", (unsigned long long)number);
	size_t at = 0;
	for (int i = 0; i < length && at + 2 < bytes; i++) {
		if (i > 0 && (length - i) % 3 == 0)
			text[at++] = ',';
		text[at++] = digits[i];
	}
	text[at] = '\0';
}

// Text as one row: the characters the font lacks as "?", newlines as spaces, and cut short with "..." past the row's
// cells.
static void fit_row(const char *text, char *row, size_t bytes)
{
	glyphs_fit(text, strlen(text), row, bytes);
	size_t at = 0;
	for (uint32_t cells = 0; row[at]; cells++) {
		if (cells == COLUMNS - 3) {
			// Cut here if what's left takes more than the three cells "..." would.
			size_t rest = at;
			uint32_t left = 0;
			while (row[rest] && left <= 3) {
				rest += glyphs_length(row + rest);
				left++;
			}
			if (left > 3) {
				snprintf(row + at, bytes - at, "...");
				break;
			}
		}
		if (row[at] == '\n')
			row[at] = ' ';
		at += glyphs_length(row + at);
	}
}

// The Scene's title from its Scene info, or the name of its file (path's last part) if it has none.
static void title_or_name(const uint8_t *info, uint32_t info_bytes, const char *path, char *title, size_t bytes)
{
	if (!scene_info_value(info, info_bytes, "title", title, bytes))
		snprintf(title, bytes, "%s", file_name(path));
}

// Reads the start of entry's Scene file, for the rows under the list: its title (its file's name if it has none), its
// Splat count and its licence.
static void read_detail(Screens *screens, uint32_t entry)
{
	screens->detail_entry = entry;
	const char *const name = screens->list.names[entry];
	char path[SCREENS_PATH_BYTES];
	snprintf(path, sizeof path, "%s/%s", screens->folder, name);
	static uint8_t start[SCENE_HEAD_BYTES];
	uint32_t bytes = 0;
	SceneHead head;
	char title[SCREENS_ROW_BYTES] = "";
	char rows[SCREENS_DETAIL_ROWS][SCREENS_ROW_BYTES];
	if (!NT_SUCCESS(files_read_start(path, start, sizeof start, &bytes)) || !scene_head(start, bytes, &head)) {
		fit_row(name, rows[0], sizeof rows[0]);
		snprintf(rows[1], sizeof rows[1], "Not a Scene file XenoSplat can read");
		rows[2][0] = '\0';
	} else {
		title_or_name(head.info, head.info_bytes, name, title, sizeof title);
		fit_row(title, rows[0], sizeof rows[0]);
		char count[24];
		with_commas(head.splat_count, count, sizeof count);
		snprintf(rows[1], sizeof rows[1], "%s Splat%s", count, head.splat_count == 1 ? "" : "s");
		char licence[SCREENS_ROW_BYTES];
		if (!scene_info_value(head.info, head.info_bytes, "licence", licence, sizeof licence))
			snprintf(licence, sizeof licence, "%s", no_licence);
		fit_row(licence, rows[2], sizeof rows[2]);
	}
	snprintf(screens->detail, sizeof screens->detail, "%s\n%s\n%s", rows[0], rows[1], rows[2]);
}

// Appends "label: value", wrapped to the page's cells, as the page's next rows.
static void add_info_rows(Screens *screens, size_t *at, const char *label, const char *value)
{
	static char text[SCENE_INFO_MAX_BYTES + 64];
	static char fitted[sizeof text];
	static char lines[sizeof text + sizeof text / COLUMNS + 1];
	snprintf(text, sizeof text, "%s: %s", label, value);
	glyphs_fit(text, strlen(text), fitted, sizeof fitted);
	wrap(fitted, COLUMNS, lines, sizeof lines);
	char *const page = screens->info_page;
	const size_t bytes = sizeof screens->info_page;
	// Once a field doesn't fit, none after it is added, so that the page never skips one.
	if (*at + strlen(lines) + 2 > bytes) {
		*at = bytes;
		return;
	}
	*at += (size_t)snprintf(page + *at, bytes - *at, "%s%s", *at ? "\n" : "", lines);
	screens->info_rows++;
	for (const char *c = lines; *c; c++)
		screens->info_rows += *c == '\n';
}

// The info page of the Scene flown: each Scene info field it has, "No licence given" for a licence it hasn't, then
// the file's name and numbers.
static void open_info(Screens *screens)
{
	const CoreScene *const scene = &screens->scenes[screens->flown];
	screens->info_page[0] = '\0';
	screens->info_rows = 0;
	screens->info_first = 0;
	size_t at = 0;
	static char value[SCENE_INFO_MAX_BYTES + 1];
	for (size_t f = 0; f < sizeof info_fields / sizeof info_fields[0]; f++) {
		const bool given =
			scene_info_value(scene->scene.info, scene->scene.info_bytes, info_fields[f].key, value, sizeof value);
#ifdef VIEWER_BREAK_LICENCE
		// Broken on purpose: a Scene with no licence shows no licence row.
		if (!given)
			continue;
#else
		if (!given && strcmp(info_fields[f].key, "licence") == 0)
			snprintf(value, sizeof value, "%s", no_licence);
		else if (!given)
			continue;
#endif
		add_info_rows(screens, &at, info_fields[f].label, value);
	}
	add_info_rows(screens, &at, "File", file_name(scene->name));
	char count[24];
	with_commas(scene->scene.splat_count, count, sizeof count);
	add_info_rows(screens, &at, "Splats", count);
	with_commas(scene->scene.chunk_count, count, sizeof count);
	add_info_rows(screens, &at, "Chunks", count);
	with_commas(scene->file_bytes, count, sizeof count);
	snprintf(value, sizeof value, "%s bytes", count);
	add_info_rows(screens, &at, "Size", value);
	screens->held_step = 0;
	screens->screen = SCREEN_INFO;
}

// The credit of the Scene just loaded: "title · author · licence", its file's name for a title it hasn't, the title
// alone for a licence it hasn't. The title and the author are each cut to a row, so that the licence always shows.
static void make_credit(Screens *screens, const CoreScene *scene, double now)
{
	static char value[SCENE_INFO_MAX_BYTES + 1];
	const uint8_t *const info = scene->scene.info;
	const uint32_t info_bytes = scene->scene.info_bytes;
	char title[SCREENS_ROW_BYTES];
	char author[SCREENS_ROW_BYTES] = "";
	char licence[SCREENS_CREDIT_BYTES] = "";
	title_or_name(info, info_bytes, scene->name, value, sizeof value);
	fit_row(value, title, sizeof title);
	if (scene_info_value(info, info_bytes, "licence", value, sizeof value)) {
		glyphs_fit(value, strlen(value), licence, sizeof licence);
		for (char *c = licence; *c; c++)
			if (*c == '\n')
				*c = ' ';
		if (scene_info_value(info, info_bytes, "author", value, sizeof value))
			fit_row(value, author, sizeof author);
	}
	char credit[2 * SCREENS_ROW_BYTES + SCREENS_CREDIT_BYTES];
	snprintf(credit, sizeof credit, "%s%s%s%s%s", title, author[0] ? middle_dot : "", author,
		licence[0] ? middle_dot : "", licence);
	wrap(credit, COLUMNS, screens->credit, sizeof screens->credit);
	// Its rows, at most SCREENS_CREDIT_ROWS: the rest cut off.
	screens->credit_rows = 1;
	for (char *c = screens->credit; *c; c++) {
		if (*c != '\n')
			continue;
		if (screens->credit_rows == SCREENS_CREDIT_ROWS) {
			*c = '\0';
			break;
		}
		screens->credit_rows++;
	}
	screens->credit_began = now;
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
	screens->failure[0] = '\0';
	screens->detail_entry = UINT32_MAX;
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

// The step to take this frame for the step the pad holds: the step once when it's first held, then again after the
// first delay, then at the repeat's pace; 0 otherwise.
static int32_t repeat_step(Screens *screens, int32_t step, double now)
{
	if (step != screens->held_step) {
		screens->held_step = step;
		screens->next_repeat = now + first_repeat;
		return step;
	}
	if (!step || now < screens->next_repeat)
		return 0;
	screens->next_repeat += repeat;
	if (screens->next_repeat < now)
		screens->next_repeat = now + repeat;
	return step;
}

// Moves the highlight by step entries, stopping at either end, and scrolls the list to keep it shown.
static void move(Screens *screens, int32_t step)
{
	const int32_t count = (int32_t)screens->list.count;
	if (count == 0)
		return;
	screens->failure[0] = '\0';
	int32_t at = (int32_t)screens->highlighted + step;
	at = at < 0 ? 0 : at >= count ? count - 1 : at;
	screens->highlighted = (uint32_t)at;
	if (screens->highlighted < screens->first_shown)
		screens->first_shown = screens->highlighted;
	else if (screens->highlighted >= screens->first_shown + LIST_ROWS)
		screens->first_shown = screens->highlighted - LIST_ROWS + 1;
}

// Back to the browser, which says why the load failed, and whether the Scene flown was dropped for it.
static void load_failed(Screens *screens, const CoreFailure *failure, ScreensEvents *events)
{
	xsdk_log_write("splat: %s couldn't be loaded: %s: 0x%08X", screens->load_path, failure->reason,
		(unsigned)failure->status);
	snprintf(screens->failure, sizeof screens->failure, "%s couldn't be opened: %s.", file_name(screens->load_path),
		failure->reason);
#ifndef VIEWER_BREAK_DROPPED
	if (screens->dropped) {
		const size_t at = strlen(screens->failure);
		snprintf(screens->failure + at, sizeof screens->failure - at, " %s was closed to make room for it.",
			file_name(screens->dropped_name));
	}
#endif
	screens->screen = SCREEN_BROWSER;
	screens->held_step = 0;
	events->failed = true;
}

// Starts reading the Scene file at load_path into the free slot.
static void start_load(Screens *screens, ScreensEvents *events)
{
	const NTSTATUS status = load_start(&screens->load, free_slot(screens), screens->load_path);
	if (!NT_SUCCESS(status)) {
		CoreFailure failure = { .status = status };
		snprintf(failure.reason, sizeof failure.reason, "its load couldn't be started");
		load_failed(screens, &failure, events);
		return;
	}
	screens->screen = SCREEN_LOADING;
}

// The read has finished: the Scene's upload, then flying it from its Start camera in place of the Scene flown. If
// memory ran out with a Scene flown, that's dropped and the load tried again.
static void finish_load(Screens *screens, const ScreensInput *input, ScreensEvents *events)
{
	CoreScene *const scene = free_slot(screens);
	CoreFailure failure = screens->load.failure;
	if (!screens->load.succeeded || !core_upload(scene, &failure)) {
		// Only memory the Scene flown holds is worth its dropping; the load is read again from the start, as its read
		// freed what it took.
		if (failure.status == STATUS_NO_MEMORY && flown_slot(screens)->loaded && !screens->dropped) {
			xsdk_log_write("splat: %s is closed to make room for %s", flown_slot(screens)->name, screens->load_path);
			snprintf(screens->dropped_name, sizeof screens->dropped_name, "%s", flown_slot(screens)->name);
			screens->dropped = true;
			unload(screens, flown_slot(screens));
#ifdef VIEWER_BREAK_RETRY
			// Broken on purpose: the load isn't tried again once the Scene flown is dropped.
			load_failed(screens, &failure, events);
#else
			start_load(screens, events);
#endif
			return;
		}
		load_failed(screens, &failure, events);
		return;
	}
	unload(screens, flown_slot(screens));
	screens->flown = !screens->flown;
	core_start_camera(scene, &screens->start);
	flight_begin(&screens->flight, &screens->start, scene->speed);
	make_credit(screens, scene, input->seconds);
	perf_scene(screens->perf, scene->splat_count);
	screens->overlay_made = -1.0;
	screens->screen = SCREEN_FLYING;
	events->loaded = true;
	events->load_seconds = input->seconds - screens->load_began;
}

// A on entry: its Scene file's load begins, the Scene flown kept until it's done.
static void begin_load(Screens *screens, uint32_t entry, const ScreensInput *input, ScreensEvents *events)
{
	snprintf(screens->load_path, sizeof screens->load_path, "%s/%s", screens->folder, screens->list.names[entry]);
	screens->failure[0] = '\0';
	screens->dropped = false;
	screens->load_began = input->seconds;
#ifdef VIEWER_BREAK_KEEP
	// Broken on purpose: the Scene flown is torn down before the load, so a load that fails leaves none.
	unload(screens, flown_slot(screens));
#endif
	start_load(screens, events);
#ifdef VIEWER_BREAK_BLOCKING
	// Broken on purpose: the drawing thread waits for the read, so no frame is presented while it runs.
	if (screens->screen == SCREEN_LOADING) {
		load_wait(&screens->load);
		load_finished(&screens->load);
		finish_load(screens, input, events);
	}
#endif
}

static ScreensEvents update_browser(Screens *screens, const ScreensInput *input, uint16_t pressed)
{
	const INPUT_GAMEPAD *const pad = &input->pad;
	ScreensEvents events = { 0 };
#ifndef VIEWER_BREAK_BACK
	if (pressed & INPUT_GAMEPAD_BACK) {
		events.ended = true;
		return events;
	}
#endif
	if (pressed & INPUT_GAMEPAD_B && flown_slot(screens)->loaded) {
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
		begin_load(screens, entry, input, &events);
		return events;
	}
	const int32_t step = repeat_step(screens, step_held(pad), input->seconds);
	if (step)
		move(screens, step);
	return events;
}

static void open_menu(Screens *screens)
{
	screens->screen = SCREEN_MENU;
	screens->menu_highlighted = SCREENS_MENU_RESUME;
	screens->held_step = 0;
	screens->kept = false;
}

static void update_flying(Screens *screens, const INPUT_GAMEPAD *pad, uint16_t pressed, float step)
{
#ifdef VIEWER_BREAK_PAUSE
	// Broken on purpose: Start goes to the flight, which returns to the Start camera, and no menu opens.
	const uint16_t menu_button = 0;
#else
	const uint16_t menu_button = INPUT_GAMEPAD_START;
#endif
	if (pressed & menu_button) {
		open_menu(screens);
		return;
	}
	if (pressed & INPUT_GAMEPAD_BACK) {
#ifdef VIEWER_BREAK_CYCLE
		// Broken on purpose: Back skips a level.
		screens->overlay = (screens->overlay + 2) % SETTINGS_OVERLAY_LEVELS;
#else
		screens->overlay = (screens->overlay + 1) % SETTINGS_OVERLAY_LEVELS;
#endif
		screens->overlay_made = -1.0;
#ifdef VIEWER_BREAK_UNSAVED
		// Broken on purpose: the level isn't written.
#else
		settings_write(screens->settings, screens->overlay);
#endif
	}
	// Start belongs to the menu here, not to the flight's own return to the Start camera, and Back to the overlay.
	INPUT_GAMEPAD flown = *pad;
	flown.buttons &= (uint16_t)~(menu_button | INPUT_GAMEPAD_BACK);
	flight_update(&screens->flight, &flown, step);
}

// Back to the flight from the menu, the camera where it was.
static void resume(Screens *screens)
{
#ifdef VIEWER_BREAK_RESUME
	// Broken on purpose: resuming starts the flight again from the Start camera.
	flight_begin(&screens->flight, &screens->start, flown_slot(screens)->speed);
#endif
	screens->screen = SCREEN_FLYING;
}

static ScreensEvents update_menu(Screens *screens, const INPUT_GAMEPAD *pad, uint16_t pressed, double now)
{
	ScreensEvents events = { 0 };
	if (pressed & (INPUT_GAMEPAD_B | INPUT_GAMEPAD_START)) {
		resume(screens);
		return events;
	}
	if (pressed & INPUT_GAMEPAD_A) {
		switch ((ScreensMenuEntry)screens->menu_highlighted) {
		case SCREENS_MENU_RESUME:
			resume(screens);
			break;
		case SCREENS_MENU_INFO:
#ifndef VIEWER_BREAK_INFO
			open_info(screens);
#endif
			break;
		case SCREENS_MENU_OPEN:
#ifdef VIEWER_BREAK_OPEN
			// Broken on purpose: the Scene is torn down on the way to the browser, so B there has no flight to go back
			// to.
			unload(screens, flown_slot(screens));
#endif
			enter_browser(screens);
			break;
		case SCREENS_MENU_START_CAMERA:
#ifndef VIEWER_BREAK_HOME
			flight_begin(&screens->flight, &screens->start, flown_slot(screens)->speed);
#endif
			screens->screen = SCREEN_FLYING;
			break;
		case SCREENS_MENU_QUIT:
#ifndef VIEWER_BREAK_QUIT
			events.ended = true;
#endif
			break;
		case SCREENS_MENU_ENTRIES:
			break;
		}
		return events;
	}
	// The menu moves an entry at a time: a shoulder's page reaches its end.
	const int32_t step = repeat_step(screens, step_held(pad), now);
	if (step) {
		int32_t at = (int32_t)screens->menu_highlighted + step;
		at = at < 0 ? 0 : at >= SCREENS_MENU_ENTRIES ? SCREENS_MENU_ENTRIES - 1 : at;
		screens->menu_highlighted = (uint32_t)at;
	}
	return events;
}

// The info page: B back to the menu; up and down scroll a row, the shoulder buttons a page, within its rows.
static void update_info(Screens *screens, const INPUT_GAMEPAD *pad, uint16_t pressed, double now)
{
	if (pressed & INPUT_GAMEPAD_B) {
		screens->screen = SCREEN_MENU;
		return;
	}
	// The shoulder buttons move a page of the info page's rows, not of the list's.
	int32_t step = repeat_step(screens, step_held(pad), now);
	const int32_t page = SCREENS_PAGE_ROWS;
	step = step == LIST_ROWS ? page : step == -LIST_ROWS ? -page : step;
	const int32_t last = screens->info_rows > SCREENS_PAGE_ROWS ? (int32_t)(screens->info_rows - SCREENS_PAGE_ROWS) : 0;
	int32_t first = (int32_t)screens->info_first + step;
	first = first < 0 ? 0 : first > last ? last : first;
	screens->info_first = (uint32_t)first;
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
	switch (screens->screen) {
	case SCREEN_BROWSER:
		events = update_browser(screens, input, pressed);
		break;
	case SCREEN_LOADING:
		if (load_finished(&screens->load))
			finish_load(screens, input, &events);
		break;
	case SCREEN_FLYING:
		update_flying(screens, &input->pad, pressed, (float)step);
		break;
	case SCREEN_MENU:
		events = update_menu(screens, &input->pad, pressed, input->seconds);
		break;
	case SCREEN_INFO:
		update_info(screens, &input->pad, pressed, input->seconds);
		break;
	}
	screens->now = input->seconds;
	// The rows under the list describe the entry highlighted, read again when the highlight moves.
	if (screens->screen == SCREEN_BROWSER && screens->list.count) {
		uint32_t entry = screens->highlighted;
#ifdef VIEWER_BREAK_NEIGHBOUR
		// Broken on purpose: the rows under the list describe the entry after the one highlighted.
		entry = (entry + 1) % screens->list.count;
#endif
#ifdef VIEWER_BREAK_DETAIL
		// Broken on purpose: the rows under the list keep describing the first entry they described.
		if (screens->detail_entry == UINT32_MAX)
#else
		if (screens->detail_entry != entry)
#endif
			read_detail(screens, entry);
	}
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
	if (screens->failure[0]) {
		snprintf(text, bytes, "%s", screens->failure);
		return;
	}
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

// Text wrapped to the rows' cells from y down, at most rows lines of it.
static void draw_wrapped(int32_t y, uint32_t rows, uint32_t argb, const char *text)
{
	char lines[MESSAGE_BYTES + MESSAGE_BYTES / COLUMNS + 1];
	wrap(text, COLUMNS, lines, sizeof lines);
	char *end = lines;
	for (uint32_t row = 0; row < rows && end; row++) {
		end = strchr(end, '\n');
		if (end && row + 1 < rows)
			end++;
	}
	if (end)
		*end = '\0';
	xsdk_text_draw(SCREENS_SAFE_LEFT, y, SCREENS_SCALE, argb, lines);
}

// The message for a missing, unreadable or empty Scenes folder: where the title looked, and what to do.
static void draw_message(const Screens *screens)
{
	char text[MESSAGE_BYTES];
	screens_message(screens, text, sizeof text);
#ifdef VIEWER_BREAK_MESSAGE
	// Broken on purpose: the message in the background's colour, which the check should see as no text.
	draw_wrapped(SCREENS_LIST_TOP, LIST_ROWS, SCREENS_BACKGROUND_ARGB, text);
#else
	draw_wrapped(SCREENS_LIST_TOP, LIST_ROWS, SCREENS_TEXT_ARGB, text);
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
	if (!screens->failure[0] && screens->detail_entry != UINT32_MAX)
		xsdk_text_draw(SCREENS_SAFE_LEFT, SCREENS_DETAIL_TOP, SCREENS_SCALE, SCREENS_TEXT_ARGB, screens->detail);
	if (screens->failure[0]) {
#ifdef VIEWER_BREAK_FAILURE
		// Broken on purpose: why the load failed, in the background's colour, which the check should see as no text.
		draw_wrapped(SCREENS_DETAIL_TOP, SCREENS_DETAIL_ROWS, SCREENS_BACKGROUND_ARGB, screens->failure);
#else
		draw_wrapped(SCREENS_DETAIL_TOP, SCREENS_DETAIL_ROWS, SCREENS_WARNING_ARGB, screens->failure);
#endif
	}
	xsdk_text_draw(SCREENS_SAFE_LEFT, HINT_TOP, SCREENS_SCALE, SCREENS_HINT_ARGB,
		screens_scene(screens) ? "A open   B back to the Scene   Back quit" : "A open   Back quit");
}

// The loading screen: "Loading" and the Scene's title (its file's name until the Scene info is read), and a bar of
// how far the load has got.
static void draw_loading(const Screens *screens)
{
	xsdk_gpu_set_target(CORE_FRAME_WIDTH, CORE_FRAME_HEIGHT);
	xsdk_text_draw(SCREENS_SAFE_LEFT, HEADING_TOP, SCREENS_SCALE, SCREENS_TEXT_ARGB, heading);
	char title[SCREENS_PATH_BYTES];
	if (!core_progress_title(&screens->load.progress, title, sizeof title))
		snprintf(title, sizeof title, "%s", file_name(screens->load_path));
	char text[sizeof title + 16];
	snprintf(text, sizeof text, "Loading %s", title);
	char row[SCREENS_ROW_BYTES];
	fit_row(text, row, sizeof row);
#ifdef VIEWER_BREAK_LOADING
	// Broken on purpose: the loading screen's words in the background's colour, which the check should see as none.
	xsdk_text_draw(SCREENS_SAFE_LEFT, SCREENS_LIST_TOP, SCREENS_SCALE, SCREENS_BACKGROUND_ARGB, row);
#else
	xsdk_text_draw(SCREENS_SAFE_LEFT, SCREENS_LIST_TOP, SCREENS_SCALE, SCREENS_TEXT_ARGB, row);
#endif
	const float fraction = core_progress_fraction(&screens->load.progress);
	const uint32_t filled = (uint32_t)(fraction * BAR_CELLS + 0.5f);
	char bar[BAR_CELLS * (sizeof full_block - 1) + 1];
	size_t at = 0;
	for (uint32_t cell = 0; cell < BAR_CELLS; cell++, at += sizeof full_block - 1)
		memcpy(bar + at, full_block, sizeof full_block - 1);
	bar[at] = '\0';
	// The whole bar dim, then the part done over it.
#ifdef VIEWER_BREAK_LOADING
	// Broken on purpose: no bar.
	return;
#endif
	xsdk_text_draw(SCREENS_SAFE_LEFT, SCREENS_BAR_TOP, SCREENS_SCALE, SCREENS_HINT_ARGB, bar);
	bar[(filled < BAR_CELLS ? filled : BAR_CELLS) * (sizeof full_block - 1)] = '\0';
	if (filled)
		xsdk_text_draw(SCREENS_SAFE_LEFT, SCREENS_BAR_TOP, SCREENS_SCALE, SCREENS_TEXT_ARGB, bar);
}

// A row of the menu: a marker if it's highlighted.
static void draw_menu_entry(const char *name, bool highlighted, int32_t y)
{
	char row[COLUMNS + 1];
	snprintf(row, sizeof row, "%s%s", highlighted ? "> " : "  ", name);
	xsdk_text_draw(SCREENS_SAFE_LEFT, y, SCREENS_SCALE, highlighted ? SCREENS_HIGHLIGHT_ARGB : SCREENS_TEXT_ARGB, row);
}

// The info page's rows from the first shown, as many as fit.
static void draw_info(const Screens *screens)
{
	xsdk_text_draw(SCREENS_SAFE_LEFT, HEADING_TOP, SCREENS_SCALE, SCREENS_TEXT_ARGB, "Scene info");
	const char *start = screens->info_page;
	for (uint32_t row = 0; row < screens->info_first && start; row++) {
		start = strchr(start, '\n');
		if (start)
			start++;
	}
	if (start) {
		static char shown[SCREENS_INFO_PAGE_BYTES];
		snprintf(shown, sizeof shown, "%s", start);
		char *end = shown;
		for (uint32_t row = 0; row < SCREENS_PAGE_ROWS && end; row++)
			end = strchr(end + (row > 0), '\n');
		if (end)
			*end = '\0';
		xsdk_text_draw(SCREENS_SAFE_LEFT, SCREENS_LIST_TOP, SCREENS_SCALE, SCREENS_TEXT_ARGB, shown);
	}
	xsdk_text_draw(SCREENS_SAFE_LEFT, HINT_TOP, SCREENS_SCALE, SCREENS_HINT_ARGB,
		screens->info_rows > SCREENS_PAGE_ROWS ? "B back   Up and down scroll" : "B back");
}

// The credit, in the bottom left corner for SCREENS_CREDIT_SECONDS after a load, fading over the last of them.
static void draw_credit(const Screens *screens)
{
	const double shown = screens->now - screens->credit_began;
#ifdef VIEWER_BREAK_CREDIT
	// Broken on purpose: the credit shows only once its time is up.
	const double since = shown - SCREENS_CREDIT_SECONDS;
#else
	const double since = shown;
#endif
	if (!screens->credit[0] || since < 0.0 || since >= SCREENS_CREDIT_SECONDS)
		return;
	const double fade =
		since < credit_full ? 1.0 : (SCREENS_CREDIT_SECONDS - since) / (SCREENS_CREDIT_SECONDS - credit_full);
	const uint32_t alpha = (uint32_t)(fade * 255.0 + 0.5);
	xsdk_text_draw(SCREENS_SAFE_LEFT, SCREENS_SAFE_BOTTOM - (int32_t)screens->credit_rows * SCREENS_ROW, SCREENS_SCALE,
		alpha << 24 | (SCREENS_TEXT_ARGB & 0xFFFFFF), screens->credit);
}

// The Stats overlay's text for its level: empty when off.
static void make_overlay(Screens *screens)
{
	char *const text = screens->overlay_text;
	const size_t bytes = sizeof screens->overlay_text;
	text[0] = '\0';
#ifdef VIEWER_BREAK_OFF
	// Broken on purpose: off shows the frame rate.
	const bool off = false;
#else
	const bool off = screens->overlay == SETTINGS_OVERLAY_OFF;
#endif
	if (off)
		return;
	PerfFigures figures;
	perf_figures(screens->perf, &figures);
	size_t at = (size_t)snprintf(text, bytes, "%.1f fps", figures.fps);
#ifdef VIEWER_BREAK_SHORT
	// Broken on purpose: everything shows the frame rate alone.
	return;
#endif
	if (screens->overlay != SETTINGS_OVERLAY_ALL)
		return;
	const CoreScene *const scene = flown_slot(screens);
	char visible[24];
	char total[24];
	char memory[24];
	with_commas(screens->drawn_splats, visible, sizeof visible);
	with_commas(scene->splat_count, total, sizeof total);
	with_commas(core_memory_in_use(), memory, sizeof memory);
	uint32_t chunks = 0;
	uint32_t chunk_count = 0;
	core_chunks(scene, &chunks, &chunk_count);
	const float *const eye = screens->camera.eye;
	snprintf(text + at, bytes - at,
		"\nframe %.2f ms median, %.2f ms p99; %u vblanks missed\nGPU %.2f ms median, %.2f ms p99\n"
		"sort %.2f ms median, %.2f ms p99; copy %.2f ms median, %.2f ms p99; %.1f sorts a second\n"
		"%s of %s Splats visible; %u of %u Chunks drawn\ncamera at %.2f, %.2f, %.2f\nmemory %s bytes in use\n"
		"XenoSplat %s, %s, built %s",
		figures.frame.median_ms, figures.frame.p99_ms, (unsigned)figures.missed, figures.gpu.median_ms,
		figures.gpu.p99_ms, figures.sort.median_ms, figures.sort.p99_ms, figures.copy.median_ms, figures.copy.p99_ms,
		figures.sorts_per_second, visible, total, (unsigned)chunks, (unsigned)chunk_count, (double)eye[0],
		(double)eye[1], (double)eye[2], memory, XENOSPLAT_VERSION, build_commit, build_time);
}

// The Stats overlay over the flight, its figures made again twice a second, with a shadow a pixel down and right so
// that it reads over a bright Scene.
static void draw_overlay(Screens *screens)
{
	if (screens->overlay_made < 0.0 || screens->now - screens->overlay_made >= overlay_seconds ||
		screens->now < screens->overlay_made) {
		make_overlay(screens);
		screens->overlay_made = screens->now;
	}
	if (!screens->overlay_text[0])
		return;
	xsdk_text_draw(SCREENS_SAFE_LEFT + 1, SCREENS_SAFE_TOP + 1, 1, 0xFF000000, screens->overlay_text);
	xsdk_text_draw(SCREENS_SAFE_LEFT, SCREENS_SAFE_TOP, 1, SCREENS_OVERLAY_ARGB, screens->overlay_text);
}

// The pause menu or the info page, over the flight's last frame dimmed. The menu's first frame keeps the flight's
// frame, drawn once more from the same camera, before drawing over it.
static void draw_paused(Screens *screens, bool exact)
{
	if (!screens->kept) {
		SortTaken taken;
		core_draw(screens->core, flown_slot(screens), &screens->camera, screens->constants, exact, &taken);
		backdrop_keep(&screens->backdrop, screens->cleared_argb);
		screens->kept = true;
	}
	backdrop_draw(&screens->backdrop);
	if (screens->screen == SCREEN_MENU) {
		xsdk_text_draw(SCREENS_SAFE_LEFT, HEADING_TOP, SCREENS_SCALE, SCREENS_TEXT_ARGB, "Paused");
		for (uint32_t entry = 0; entry < SCREENS_MENU_ENTRIES; entry++)
			draw_menu_entry(menu_names[entry], entry == screens->menu_highlighted,
				SCREENS_LIST_TOP + (int32_t)entry * SCREENS_ROW);
		xsdk_text_draw(SCREENS_SAFE_LEFT, HINT_TOP, SCREENS_SCALE, SCREENS_HINT_ARGB, "A choose   B resume");
		return;
	}
	draw_info(screens);
}

void screens_draw(Screens *screens, bool exact)
{
	// The frame's eDRAM was cleared for the screen shown last frame. Drawing another screen over that would show it on
	// the wrong background for a frame, so this frame stays that colour alone. The menu and info page cover the frame
	// with the flight's, so they share its background.
	const uint32_t background = screens->screen == SCREEN_BROWSER || screens->screen == SCREEN_LOADING
		? SCREENS_BACKGROUND_ARGB
		: flown_slot(screens)->background_argb;
	if (background != screens->cleared_argb) {
		xsdk_gpu_set_target(CORE_FRAME_WIDTH, CORE_FRAME_HEIGHT);
		screens->cleared_argb = background;
		return;
	}
	if (screens->screen == SCREEN_BROWSER) {
		draw_browser(screens);
		return;
	}
	if (screens->screen == SCREEN_LOADING) {
		draw_loading(screens);
		return;
	}
	if (screens->screen != SCREEN_FLYING) {
		draw_paused(screens, exact);
		return;
	}
	SortTaken taken;
	screens->drawn_splats =
		core_draw(screens->core, flown_slot(screens), &screens->camera, screens->constants, exact, &taken);
	perf_drawn(screens->perf, screens->drawn_splats);
	if (taken.taken)
		perf_sorted(screens->perf, taken.sort_us, taken.copy_us);
	draw_credit(screens);
	draw_overlay(screens);
}

const char *screens_overlay(const Screens *screens)
{
	return screens->overlay_text;
}

uint32_t screens_background(const Screens *screens)
{
	return screens->cleared_argb;
}

SortCounts screens_close(Screens *screens)
{
	// A read under way finishes first: its Scene is torn down with the other.
	load_wait(&screens->load);
	unload(screens, &screens->scenes[0]);
	unload(screens, &screens->scenes[1]);
	files_list_free(&screens->list);
	backdrop_close(&screens->backdrop);
	return screens->sorts;
}

const FilesList *screens_list(const Screens *screens)
{
	return &screens->list;
}

const CoreScene *screens_scene(const Screens *screens)
{
	const CoreScene *const scene = &screens->scenes[screens->flown];
	return scene->loaded ? scene : NULL;
}
