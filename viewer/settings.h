// The Viewer's settings, kept in a file beside it between runs: the Stats overlay's level, one line, "overlay: off",
// "overlay: fps" or "overlay: all". A file that's missing, can't be read or holds anything else means off, and the
// Viewer goes on, so that deleting it is always safe; a missing one isn't logged, and one that can't be read is
// logged as every failed call is.
#ifndef SPLAT_SETTINGS_H
#define SPLAT_SETTINGS_H

#include "xsdk/kernel.h"

enum {
	// More than any of the lines, so that a longer file is read whole and found to hold something else.
	SETTINGS_MOST_BYTES = 64,
};

// The Stats overlay's levels, in the order Back steps through them.
typedef enum {
	SETTINGS_OVERLAY_OFF,
	SETTINGS_OVERLAY_FPS,
	SETTINGS_OVERLAY_ALL,
	SETTINGS_OVERLAY_LEVELS,
} SettingsOverlay;

// The level the file name (relative to the title's folder) holds; off for any file but one of the three lines.
SettingsOverlay settings_read(const char *name);
// Writes the level into the file name. A failure is logged with its call and status.
NTSTATUS settings_write(const char *name, SettingsOverlay overlay);

#endif
