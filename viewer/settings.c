#include "settings.h"

#include <stdlib.h>
#include <string.h>

#include "files.h"

enum {
	// More than any of the lines, so that a longer file is read whole and found to hold something else.
	SETTINGS_BYTES = 64,
};

// Each level's line, by SettingsOverlay.
static const char *const lines[SETTINGS_OVERLAY_LEVELS] = { "overlay: off\n", "overlay: fps\n", "overlay: all\n" };

SettingsOverlay settings_read(const char *name)
{
	uint8_t data[SETTINGS_BYTES];
	uint32_t bytes = 0;
#ifdef VIEWER_BREAK_DEFAULT
	// Broken on purpose: a file that's missing or holds anything else means frame rate, not off.
	const SettingsOverlay otherwise = SETTINGS_OVERLAY_FPS;
#else
	const SettingsOverlay otherwise = SETTINGS_OVERLAY_OFF;
#endif
	if (!NT_SUCCESS(files_read_start(name, data, sizeof data, &bytes)))
		return otherwise;
	// The line, with or without its newline; one written on a PC may end "\r\n".
	while (bytes && (data[bytes - 1] == '\n' || data[bytes - 1] == '\r'))
		bytes--;
	for (uint32_t level = 0; level < SETTINGS_OVERLAY_LEVELS; level++)
		if (bytes == strlen(lines[level]) - 1 && memcmp(data, lines[level], bytes) == 0)
			return (SettingsOverlay)level;
	return otherwise;
}

NTSTATUS settings_write(const char *name, SettingsOverlay overlay)
{
	return files_write(name, lines[overlay], (uint32_t)strlen(lines[overlay]));
}
