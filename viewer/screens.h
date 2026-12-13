// The Viewer's screens: the browser of the Scenes folder, flying through the Scene chosen from it, the pause menu and
// the info page. Each frame screens_update takes the pad and the time from its caller, and does what they ask (moving
// through a list, loading a Scene, flying); screens_draw then draws the frame. The screens never read a controller or
// a clock themselves: the Viewer passes the real ones, and the Check title a script and a clock it steps.
//
// Buttons:
// - Browser: A loads the highlighted Scene; B goes back to the flight, if a Scene is loaded; Back ends the screens; the
//   D-pad or left stick moves one entry, the shoulder buttons a page.
// - Loading: no button. The Scene file is read on a worker thread (load.h) while the loading screen shows its title
//   and a progress bar. The Scene being flown stays loaded until the new one has; if memory can't hold both, it's
//   dropped and the load tried again. A load that fails goes back to the browser, which says why, and whether the
//   Scene being flown was dropped.
// - Flying: Start opens the pause menu; Back steps the Stats overlay to its next level, off, frame rate, everything,
//   and writes it to the settings file (settings.h); the sticks, triggers and left stick click fly as flight.h says.
// - Pause menu, over the flight's last frame, kept and dimmed, with the sort's workers idle: A chooses the entry
//   highlighted (ScreensMenuEntry); B or Start resumes; the D-pad or left stick moves one entry, a shoulder button to
//   the first or last.
// - Info page: everything the Scene file says of its Scene, and its numbers. B goes back to the pause menu; the D-pad
//   or left stick scrolls a row, the shoulder buttons a page.
//
// The browser shows the highlighted Scene's title, Splat count and licence under its list, read from the start of
// that one file. For five seconds after each load the credit, "title · author · licence" (the title alone when the
// Scene gives no licence), shows in the bottom left corner, fading over its last second. Characters the font lacks
// show as "?" (glyphs.h).
//
// The Stats overlay, at the font's own size in the top left corner, from the caller's Perf, which the screens tell of
// each flight frame's Splats and sorts: at the frame rate level, the frames a second; at everything, as well, frame,
// GPU, sort and copy times as median and 99th percentile over the last PERF_PERIOD_S seconds, vblanks missed, Splats
// visible out of the Scene's, Chunks drawn out of its, sorts a second, the camera's position, memory in use and the
// build. It's read from the settings file when the screens open, and its figures change twice a second.
//
// Every call is the drawing thread's: loading makes GPU calls, and the GPU layer holds no locks.
#ifndef SPLAT_SCREENS_H
#define SPLAT_SCREENS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "backdrop.h"
#include "core.h"
#include "files.h"
#include "flight.h"
#include "load.h"
#include "perf.h"
#include "settings.h"
#include "xsdk/kernel.h"

enum {
	// Everything drawn stays inside the middle 90% of the frame, which every TV shows.
	SCREENS_SAFE_LEFT = CORE_FRAME_WIDTH / 20,
	SCREENS_SAFE_TOP = CORE_FRAME_HEIGHT / 20,
	SCREENS_SAFE_RIGHT = CORE_FRAME_WIDTH - CORE_FRAME_WIDTH / 20,
	SCREENS_SAFE_BOTTOM = CORE_FRAME_HEIGHT - CORE_FRAME_HEIGHT / 20,
	// The browser's text, at twice the font's size, and its colours.
	SCREENS_SCALE = 2,
	SCREENS_ROW = 20 * SCREENS_SCALE,
	// The cells a row holds at that size, and the most bytes its UTF-8 takes, four a character, with the terminator.
	SCREENS_COLUMNS = (CORE_FRAME_WIDTH - 2 * (CORE_FRAME_WIDTH / 20)) / (10 * SCREENS_SCALE),
	SCREENS_ROW_BYTES = 4 * SCREENS_COLUMNS + 1,
	SCREENS_BACKGROUND_ARGB = 0xFF141A22,
	SCREENS_TEXT_ARGB = 0xFFF0F0F0,
	SCREENS_HIGHLIGHT_ARGB = 0xFFFFD040,
	SCREENS_HINT_ARGB = 0xFF8A94A0,
	SCREENS_WARNING_ARGB = 0xFFFF9070,
	// The list's first row, where a missing or empty Scenes folder's message starts too, as does the loading screen's
	// title.
	SCREENS_LIST_TOP = SCREENS_SAFE_TOP + 2 * SCREENS_ROW,
	// The loading screen's progress bar, two rows under its title.
	SCREENS_BAR_TOP = SCREENS_LIST_TOP + 2 * SCREENS_ROW,
	// Why a load failed: its reason, and the names of the file and of the Scene dropped for it.
	SCREENS_FAILURE_BYTES = CORE_REASON_BYTES + 2 * FILES_NAME_BYTES + 96,
	// The info page's rows, from the list's first row to the hint's.
	SCREENS_PAGE_ROWS = (SCREENS_SAFE_BOTTOM - 2 * SCREENS_ROW - SCREENS_LIST_TOP) / SCREENS_ROW,
	// The info page's text, wrapped: Scene info's most, labelled, with the file's numbers.
	SCREENS_INFO_PAGE_BYTES = 2 * SCENE_INFO_MAX_BYTES,
	// The credit's most rows, the last on the safe area's last row, and how long it shows.
	SCREENS_CREDIT_ROWS = 4,
	SCREENS_CREDIT_SECONDS = 5,
	SCREENS_CREDIT_BYTES = 512,
	// The rows under the list, above the hint, where a failed load says why, or the highlighted Scene is described.
	SCREENS_DETAIL_ROWS = 3,
	SCREENS_DETAIL_TOP = SCREENS_SAFE_BOTTOM - (2 + SCREENS_DETAIL_ROWS) * SCREENS_ROW,
	// Room for "folder/name" from any folder and name, though the listing keeps only those whose path fits
	// FILES_NAME_BYTES.
	SCREENS_PATH_BYTES = 2 * FILES_NAME_BYTES + 1,
	// The Stats overlay: its rows at the font's own size from the safe area's top left corner, at the frame rate level
	// the first alone, and its text. Its colour is no Scene's background, so a check can tell its pixels.
	SCREENS_OVERLAY_ROW = 20,
	SCREENS_OVERLAY_ROWS = 8,
	SCREENS_OVERLAY_BYTES = 1024,
	SCREENS_OVERLAY_ARGB = 0xFFE8F0A0,
};

// What the screens are given each frame: the pad, as any connected controller holds it, and the time in seconds from
// any start, which only goes forward.
typedef struct {
	INPUT_GAMEPAD pad;
	double seconds;
} ScreensInput;

// What a frame's update did, for its caller to log or act on.
typedef struct {
	// Back in the browser, or Quit in the pause menu: the screens have ended, and the caller stops calling them.
	bool ended;
	// A Scene was loaded this frame: screens_scene gives it, and load_seconds how long its load took, from A.
	bool loaded;
	double load_seconds;
	// A load failed this frame: the browser shows why (screens_message).
	bool failed;
} ScreensEvents;

typedef enum {
	SCREEN_BROWSER,
	SCREEN_LOADING,
	SCREEN_FLYING,
	SCREEN_MENU,
	SCREEN_INFO,
} Screen;

// The pause menu's entries, top to bottom; Resume is highlighted each time it opens.
typedef enum {
	SCREENS_MENU_RESUME,
	SCREENS_MENU_INFO,
	SCREENS_MENU_OPEN,
	SCREENS_MENU_START_CAMERA,
	SCREENS_MENU_QUIT,
	SCREENS_MENU_ENTRIES,
} ScreensMenuEntry;

typedef struct {
	const Core *core;
	char folder[FILES_NAME_BYTES];
	// The settings file, and the Perf that times the caller's frames.
	char settings[FILES_NAME_BYTES];
	Perf *perf;
	// The Stats overlay's level, its text and when that was last made, and the Splats the last flight frame drew.
	SettingsOverlay overlay;
	char overlay_text[SCREENS_OVERLAY_BYTES];
	double overlay_made;
	uint32_t drawn_splats;
	Screen screen;
	// The browser: the Scenes folder's Scene files, how listing it went (STATUS_OBJECT_PATH_NOT_FOUND if it isn't
	// there), the entry highlighted and the first shown.
	FilesList list;
	NTSTATUS list_status;
	uint32_t highlighted;
	uint32_t first_shown;
	// The pause menu's entry highlighted.
	uint32_t menu_highlighted;
	// The direction held to move through a list, -1, 0 or 1 entries or pages, and when it next moves again.
	int32_t held_step;
	double next_repeat;
	// The highlighted entry's title, Splat count and licence, a row each, and the entry they describe (UINT32_MAX for
	// none yet).
	char detail[SCREENS_DETAIL_ROWS * SCREENS_ROW_BYTES];
	uint32_t detail_entry;
	// The info page's text, wrapped to its rows, how many rows that is, and the first shown.
	char info_page[SCREENS_INFO_PAGE_BYTES];
	uint32_t info_rows;
	uint32_t info_first;
	// The credit of the Scene loaded last, wrapped, its rows, and the time of its load. The time now, as the last
	// update gave it.
	char credit[SCREENS_CREDIT_BYTES];
	uint32_t credit_rows;
	double credit_began;
	double now;
	// Why the last load failed, in the browser until the highlight moves or another load starts; empty for none.
	char failure[SCREENS_FAILURE_BYTES];
	// Two slots for Scenes, so that the one being flown stays loaded while another loads: the Scene flown, if any, is
	// in slot flown, and a load goes into the other. The flight is through the Scene flown, from its Start camera.
	CoreScene scenes[2];
	uint32_t flown;
	Load load;
	char load_path[SCREENS_PATH_BYTES];
	double load_began;
	// The Scene flown was dropped to make room for the load, whose name was this.
	bool dropped;
	char dropped_name[FILES_NAME_BYTES];
	Camera start;
	// What the sorts of every Scene torn down so far did.
	SortCounts sorts;
	Flight flight;
	Camera camera;
	float constants[CAMERA_CONSTANT_GROUPS * 4];
	uint16_t last_buttons;
	double last_seconds;
	bool started;
	// The colour the last resolve cleared eDRAM to, which this frame is drawn over.
	uint32_t cleared_argb;
	// The flight's last frame, under the pause menu and the info page, and whether it's been kept since the menu
	// opened.
	Backdrop backdrop;
	bool kept;
} Screens;

// Opens the browser on the Scenes folder, folder (relative to the title's), its first Scene file highlighted, and the
// Stats overlay at the level the settings file (relative to the title's folder) holds. The core and text are open and
// stay so until screens_close, as is perf, which the caller starts and ends each frame with (perf.h). A failure is
// logged with its call and status; screens_close is still called.
NTSTATUS screens_open(Screens *screens, const Core *core, const char *folder, const char *settings, Perf *perf);
// One frame's update from the pad and the time.
ScreensEvents screens_update(Screens *screens, const ScreensInput *input);
// Draws the frame into the render target, after xsdk_present_begin; the caller resolves it, clearing to
// screens_background. With exact, a Scene is drawn in the order sorted for this frame's camera, as the Check title's
// checks need; without, the last order done, as the Viewer draws. A frame after the screen changes shows only the
// background of the screen before, which its eDRAM was cleared to; the next frame draws the new screen.
void screens_draw(Screens *screens, bool exact);
// The colour the frame's resolve clears to for the next frame: the screen's drawn this frame.
uint32_t screens_background(const Screens *screens);
// Waits for a load under way, tears down the Scenes loaded, if any, and frees the list and the backdrop. Gives what the
// sorts of every Scene loaded did.
SortCounts screens_close(Screens *screens);

// What the screens show, for the Check title: the browser's list; the message the browser shows (into text, unwrapped),
// why the last load failed or, in place of an empty list, why it's empty, and empty for neither; and the Scene flown
// (NULL for none).
const FilesList *screens_list(const Screens *screens);
void screens_message(const Screens *screens, char *text, size_t bytes);
// The Stats overlay's text, as last drawn: empty when off.
const char *screens_overlay(const Screens *screens);
const CoreScene *screens_scene(const Screens *screens);

#endif
