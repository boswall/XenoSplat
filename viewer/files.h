// Files beside the title (game:\), through the kernel's own calls, so that every failure has its NTSTATUS to log.
#ifndef SPLAT_FILES_H
#define SPLAT_FILES_H

#include <stdint.h>

#include "xsdk/kernel.h"

enum {
	// The longest relative name the title takes, its terminator included.
	FILES_NAME_BYTES = 128,
};

// A file the title read but can't use, as its contents don't match their format. The value is NT's; xsdk's kernel.h
// doesn't name it.
enum {
	STATUS_FILE_CORRUPT_ERROR = (int32_t)0xC0000102,
};

// Reads the whole of the file into memory from malloc, which the caller frees, up to max_bytes. A file that isn't
// there returns STATUS_OBJECT_NAME_NOT_FOUND without a word, as callers expect some files to be missing; any other
// failure is logged with the call's name and status.
NTSTATUS files_read(const char *name, uint32_t max_bytes, uint8_t **data, uint32_t *bytes);

// The one file beside the title whose name ends in suffix, into name: STATUS_OBJECT_NAME_NOT_FOUND for none,
// STATUS_OBJECT_NAME_COLLISION for more than one. A listing that fails is logged with the call's name and status.
NTSTATUS files_find_only(const char *suffix, char name[FILES_NAME_BYTES]);

#endif
