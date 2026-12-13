// The Viewer's screens: the browser of the Scenes folder, and flying through the Scene chosen from it. Each frame
// screens_update takes the pad and the time from its caller, and does what they ask (moving through the list, loading
// a Scene, flying); screens_draw then draws the frame. The screens never read a controller or a clock themselves: the
// Viewer passes the real ones, and the Check title a script and a clock it steps.
//
// Buttons: in the browser, A loads the highlighted Scene, B goes back to the flight if one is loaded, Back ends the
// screens, the D-pad or left stick moves one entry and the shoulder buttons a page. Flying, the pad flies as flight.h
// says, and B goes back to the browser (until the pause menu comes); Back doesn't end the screens.
//
// Every call is the drawing thread's: loading makes GPU calls, and the GPU layer holds no locks.
#ifndef SPLAT_SCREENS_H
#define SPLAT_SCREENS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core.h"
#include "files.h"
#include "flight.h"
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
	SCREENS_BACKGROUND_ARGB = 0xFF141A22,
	SCREENS_TEXT_ARGB = 0xFFF0F0F0,
	SCREENS_HIGHLIGHT_ARGB = 0xFFFFD040,
	SCREENS_HINT_ARGB = 0xFF8A94A0,
	// The list's first row, where a missing or empty Scenes folder's message starts too.
	SCREENS_LIST_TOP = SCREENS_SAFE_TOP + 2 * SCREENS_ROW,
	// Room for "folder/name" from any folder and name, though the listing keeps only those whose path fits
	// FILES_NAME_BYTES.
	SCREENS_PATH_BYTES = 2 * FILES_NAME_BYTES + 1,
};

// What the screens are given each frame: the pad, as any connected controller holds it, and the time in seconds from
// any start, which only goes forward.
typedef struct {
	INPUT_GAMEPAD pad;
	double seconds;
} ScreensInput;

// What a frame's update did, for its caller to log or act on.
typedef struct {
	// Back in the browser: the screens have ended, and the caller stops calling them.
	bool ended;
	// A Scene was loaded this frame: screens_scene gives it.
	bool loaded;
} ScreensEvents;

typedef enum {
	SCREEN_BROWSER,
	SCREEN_FLYING,
} Screen;

typedef struct {
	const Core *core;
	char folder[FILES_NAME_BYTES];
	Screen screen;
	// The browser: the Scenes folder's Scene files, how listing it went (STATUS_OBJECT_PATH_NOT_FOUND if it isn't
	// there), the entry highlighted and the first shown.
	FilesList list;
	NTSTATUS list_status;
	uint32_t highlighted;
	uint32_t first_shown;
	// The direction held to move through the list, -1, 0 or 1 entries or pages, and when it next moves again.
	int32_t held_step;
	double next_repeat;
	// The Scene loaded, if any, and the flight through it.
	CoreScene scene;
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
} Screens;

// Opens the browser on the Scenes folder, folder (relative to the title's), its first Scene file highlighted. The core
// is open and stays so until screens_close.
void screens_open(Screens *screens, const Core *core, const char *folder);
// One frame's update from the pad and the time.
ScreensEvents screens_update(Screens *screens, const ScreensInput *input);
// Draws the frame into the render target, after xsdk_present_begin; the caller resolves it, clearing to
// screens_background. With exact, a Scene is drawn in the order sorted for this frame's camera, as the Check title's
// checks need; without, the last order done, as the Viewer draws. A frame after the screen changes shows only the
// background of the screen before, which its eDRAM was cleared to; the next frame draws the new screen.
void screens_draw(Screens *screens, bool exact);
// The colour the frame's resolve clears to for the next frame: the screen's drawn this frame.
uint32_t screens_background(const Screens *screens);
// Tears down the Scene loaded, if any, and frees the list. Gives what the sorts of every Scene loaded did.
SortCounts screens_close(Screens *screens);

// What the screens show, for the Check title: the browser's list, the message the browser shows in place of an empty
// one (into text, unwrapped; empty when there's a list), and the Scene loaded (NULL for none).
const FilesList *screens_list(const Screens *screens);
void screens_message(const Screens *screens, char *text, size_t bytes);
const CoreScene *screens_scene(const Screens *screens);

#endif
