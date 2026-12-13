// Files beside the title (game:\), through the kernel's own calls, so that every failure has its NTSTATUS to log.
#ifndef SPLAT_FILES_H
#define SPLAT_FILES_H

#include <stddef.h>
#include <stdint.h>

#include "xsdk/kernel.h"

enum {
	// The longest relative name the title takes, its terminator included.
	FILES_NAME_BYTES = 128,
};

// Reads the whole of the file into memory from malloc, which the caller frees, up to max_bytes. A file that isn't
// there returns STATUS_OBJECT_NAME_NOT_FOUND without a word, as callers expect some files to be missing; any other
// failure is logged with the call's name and status.
NTSTATUS files_read(const char *name, uint32_t max_bytes, uint8_t **data, uint32_t *bytes);

// What a read has done so far, after each piece: the file's bytes in data up to read, of total. Called on the reading
// thread.
typedef void (*FilesReport)(void *context, const uint8_t *data, uint32_t read, uint32_t total);

// As files_read, in pieces, calling report (if not NULL) after the file's size is known and after each piece.
NTSTATUS files_read_reporting(
	const char *name, uint32_t max_bytes, uint8_t **data, uint32_t *bytes, FilesReport report, void *context);

// Reads up to max_bytes from the start of the file into data, the bytes read into bytes: less for a shorter file.
// Failures as files_read's.
NTSTATUS files_read_start(const char *name, uint8_t *data, uint32_t max_bytes, uint32_t *bytes);

// Why files_read returned status, in words, for a failure's message; the call that failed has logged its own line.
const char *files_read_failure(NTSTATUS status);

// The one file beside the title whose name ends in suffix, into name: STATUS_OBJECT_NAME_NOT_FOUND for none,
// STATUS_OBJECT_NAME_COLLISION for more than one. A listing that fails is logged with the call's name and status.
NTSTATUS files_find_only(const char *suffix, char name[FILES_NAME_BYTES]);

// The names of a folder's files, in order of name with case ignored.
typedef struct {
	char (*names)[FILES_NAME_BYTES];
	uint32_t count;
} FilesList;

// Lists the files directly inside folder (relative to the title's) whose names end in suffix, in any case, into list,
// which files_list_free frees; folders and other files are skipped, and so is a name too long to open as
// "folder/name". A folder that isn't there returns STATUS_OBJECT_PATH_NOT_FOUND without a word; other failures are
// logged with the call's name and status, and leave the list empty.
NTSTATUS files_list(const char *folder, const char *suffix, FilesList *list);
void files_list_free(FilesList *list);

// Writes bytes of data as the whole of the file, made if it isn't there. A failure is logged with the call's name and
// status.
NTSTATUS files_write(const char *name, const void *data, uint32_t bytes);
// Deletes the file, if it's there. A failure is logged with the call's name and status.
NTSTATUS files_delete(const char *name);

// Makes folder (relative to the title's) if it isn't there. A failure is logged with the call's name and status.
NTSTATUS files_make_folder(const char *folder);

// Where folder (relative to the title's) is, as a person would look for it: "Hdd1:\Games\XenoSplat\scenes".
void files_where(const char *folder, char *where, size_t bytes);

#endif
