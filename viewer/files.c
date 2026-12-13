#include "files.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "xsdk/log.h"

enum {
	PATH_BYTES = FILES_NAME_BYTES + 8,
	// A read reports after each piece of this many bytes.
	PIECE_BYTES = 1u << 20,
};

// The folder the title was launched from.
static const char game_root[] = "game:\\";

// "game:\" and the name, '/' turned to '\' as the kernel takes it.
static void game_path(const char *name, char path[PATH_BYTES])
{
	memcpy(path, game_root, sizeof game_root);
	size_t at = sizeof game_root - 1;
	for (; *name && at < PATH_BYTES - 1; name++)
		path[at++] = *name == '/' ? '\\' : *name;
	path[at] = '\0';
}

static NTSTATUS open_path_for(
	const char *path, uint32_t access, uint32_t disposition, uint32_t options, HANDLE *handle)
{
	const ANSI_STRING string = { (uint16_t)strlen(path), (uint16_t)(strlen(path) + 1), path };
	// A drive's name is looked up among the DOS devices (xsdk src/path.c, xsdk_path_attributes).
	const OBJECT_ATTRIBUTES attributes = { OB_DOS_DEVICES, &string, 0 };
	IO_STATUS_BLOCK io = { 0, 0 };
	*handle = 0;
	return NtCreateFile(handle, access | SYNCHRONIZE, &attributes, &io, NULL, FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ,
		disposition, options | FILE_SYNCHRONOUS_IO_NONALERT);
}

static NTSTATUS open_path_as(const char *path, uint32_t disposition, uint32_t options, HANDLE *handle)
{
	return open_path_for(path, GENERIC_READ, disposition, options, handle);
}

static NTSTATUS open_path(const char *path, uint32_t options, HANDLE *handle)
{
	return open_path_as(path, FILE_OPEN, options, handle);
}

static void close_handle(HANDLE handle, const char *path)
{
	const NTSTATUS status = NtClose(handle);
	if (!NT_SUCCESS(status))
		xsdk_log_write("splat: NtClose(%s) failed: 0x%08X", path, (unsigned)status);
}

const char *files_read_failure(NTSTATUS status)
{
	if (status == STATUS_OBJECT_NAME_NOT_FOUND)
		return "it isn't there";
	if (status == STATUS_INSUFFICIENT_RESOURCES)
		return "it's larger than the title takes";
	if (status == STATUS_NO_MEMORY)
		return "there isn't the memory for it";
	return "it can't be read";
}

NTSTATUS files_read(const char *name, uint32_t max_bytes, uint8_t **data, uint32_t *bytes)
{
	return files_read_reporting(name, max_bytes, data, bytes, NULL, NULL);
}

NTSTATUS files_read_reporting(
	const char *name, uint32_t max_bytes, uint8_t **data, uint32_t *bytes, FilesReport report, void *context)
{
	*data = NULL;
	*bytes = 0;
	char path[PATH_BYTES];
	game_path(name, path);
	HANDLE file;
	NTSTATUS status = open_path(path, FILE_NON_DIRECTORY_FILE, &file);
	if (status == STATUS_OBJECT_NAME_NOT_FOUND)
		return status;
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: NtCreateFile(%s) failed: 0x%08X", path, (unsigned)status);
		return status;
	}
	FILE_NETWORK_OPEN_INFORMATION information;
	IO_STATUS_BLOCK io = { 0, 0 };
	status = NtQueryInformationFile(
		file, &io, &information, sizeof information, FILE_NETWORK_OPEN_INFORMATION_CLASS);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: NtQueryInformationFile(%s) failed: 0x%08X", path, (unsigned)status);
		close_handle(file, path);
		return status;
	}
	if (information.end_of_file > max_bytes) {
		xsdk_log_write("splat: %s holds %llu bytes, more than the %u the title takes: 0x%08X", path,
			(unsigned long long)information.end_of_file, (unsigned)max_bytes,
			(unsigned)STATUS_INSUFFICIENT_RESOURCES);
		close_handle(file, path);
		return STATUS_INSUFFICIENT_RESOURCES;
	}
	const uint32_t size = (uint32_t)information.end_of_file;
	// One byte more, so that an empty file still has a buffer.
	uint8_t *const buffer = malloc(size + 1);
	if (!buffer) {
		xsdk_log_write("splat: malloc of %u bytes for %s failed: 0x%08X", (unsigned)size + 1, path,
			(unsigned)STATUS_NO_MEMORY);
		close_handle(file, path);
		return STATUS_NO_MEMORY;
	}
	if (report)
		report(context, buffer, 0, size);
	status = STATUS_SUCCESS;
	for (uint32_t read = 0; read < size && NT_SUCCESS(status);) {
		const uint32_t piece = size - read < PIECE_BYTES ? size - read : PIECE_BYTES;
		const uint64_t offset = read;
		io = (IO_STATUS_BLOCK){ 0, 0 };
		status = NtReadFile(file, 0, NULL, NULL, &io, buffer + read, piece, &offset);
		if (NT_SUCCESS(status) && io.information != piece) {
			status = STATUS_END_OF_FILE;
			xsdk_log_write("splat: NtReadFile(%s) read %u of %u bytes: 0x%08X", path,
				(unsigned)(read + io.information), (unsigned)size, (unsigned)status);
		} else if (!NT_SUCCESS(status)) {
			xsdk_log_write("splat: NtReadFile(%s) failed: 0x%08X", path, (unsigned)status);
		} else {
			read += piece;
			if (report)
				report(context, buffer, read, size);
		}
	}
	close_handle(file, path);
	if (!NT_SUCCESS(status)) {
		free(buffer);
		return status;
	}
	*data = buffer;
	*bytes = size;
	return STATUS_SUCCESS;
}

NTSTATUS files_read_start(const char *name, uint8_t *data, uint32_t max_bytes, uint32_t *bytes)
{
	*bytes = 0;
	char path[PATH_BYTES];
	game_path(name, path);
	HANDLE file;
	NTSTATUS status = open_path(path, FILE_NON_DIRECTORY_FILE, &file);
	if (status == STATUS_OBJECT_NAME_NOT_FOUND)
		return status;
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: NtCreateFile(%s) failed: 0x%08X", path, (unsigned)status);
		return status;
	}
	const uint64_t offset = 0;
	IO_STATUS_BLOCK io = { 0, 0 };
	status = NtReadFile(file, 0, NULL, NULL, &io, data, max_bytes, &offset);
	// A file shorter than max_bytes reads short, and an empty one ends at once.
	if (status == STATUS_END_OF_FILE)
		status = STATUS_SUCCESS;
	if (NT_SUCCESS(status))
		*bytes = (uint32_t)io.information;
	else
		xsdk_log_write("splat: NtReadFile(%s) failed: 0x%08X", path, (unsigned)status);
	close_handle(file, path);
	return status;
}

// Whether the name's last bytes are suffix, in any case: FATX keeps a name's case, and ".XSPLAT" is still a Scene file.
static bool ends_with(const char *name, uint32_t length, const char *suffix)
{
	const size_t suffix_length = strlen(suffix);
	return length >= suffix_length && strncasecmp(name + length - suffix_length, suffix, suffix_length) == 0;
}

// Calls found for each file (not folder) directly inside the folder at path whose name ends in suffix, with the name
// and its length. Clears the buffer before each query: a FAT32 stick's driver leaves next_entry_offset unwritten, and
// a stale one reads past the buffer and crashes the title later (xsdk docs/HARDWARE.md, "Listing a folder on a FAT32
// USB stick"). A folder that isn't there returns STATUS_OBJECT_PATH_NOT_FOUND without a word; other failures are
// logged with the call's name and status.
static NTSTATUS each_file(const char *path, const char *suffix, void (*found)(void *, const char *, uint32_t),
	void *context)
{
	HANDLE directory;
	NTSTATUS status = open_path(path, FILE_DIRECTORY_FILE, &directory);
	if (status == STATUS_OBJECT_NAME_NOT_FOUND || status == STATUS_OBJECT_PATH_NOT_FOUND ||
		status == STATUS_NOT_A_DIRECTORY)
		return STATUS_OBJECT_PATH_NOT_FOUND;
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: NtCreateFile(%s) failed: 0x%08X", path, (unsigned)status);
		return status;
	}
	static const char star[] = "*";
	const ANSI_STRING pattern = { 1, 2, star };
	for (uint32_t restart = 1;; restart = 0) {
		_Alignas(8) static uint8_t entries[1024];
		memset(entries, 0, sizeof entries);
		IO_STATUS_BLOCK io = { 0, 0 };
		status = NtQueryDirectoryFile(directory, 0, NULL, NULL, &io, (FILE_DIRECTORY_INFORMATION *)entries,
			sizeof entries, restart ? &pattern : NULL, restart);
		// An empty folder answers the first query with STATUS_NO_SUCH_FILE (xsdk src/dir.c).
		if (status == STATUS_NO_MORE_FILES || status == STATUS_NO_SUCH_FILE) {
			status = STATUS_SUCCESS;
			break;
		}
		if (!NT_SUCCESS(status)) {
			xsdk_log_write("splat: NtQueryDirectoryFile(%s) failed: 0x%08X", path, (unsigned)status);
			break;
		}
		for (uint32_t at = 0;;) {
			const FILE_DIRECTORY_INFORMATION *const entry = (const FILE_DIRECTORY_INFORMATION *)(entries + at);
			// A name that would run past the buffer is the driver's garbage too.
			const uint32_t length = entry->file_name_length;
			if (length > sizeof entries - at - offsetof(FILE_DIRECTORY_INFORMATION, file_name))
				break;
			if (!(entry->attributes & FILE_ATTRIBUTE_DIRECTORY) && ends_with(entry->file_name, length, suffix))
				found(context, entry->file_name, length);
			const uint32_t next = entry->next_entry_offset;
			// An offset that would leave the buffer is the driver's garbage, not another entry.
			if (!next || at + next + sizeof *entry > sizeof entries)
				break;
			at += next;
		}
	}
	close_handle(directory, path);
	return status;
}

// What files_find_only has found so far.
typedef struct {
	char *name;
	uint32_t found;
} FindOnly;

static void find_only_found(void *context, const char *name, uint32_t length)
{
	FindOnly *const only = context;
	if (length < FILES_NAME_BYTES && only->found++ == 0) {
		memcpy(only->name, name, length);
		only->name[length] = '\0';
	}
}

NTSTATUS files_find_only(const char *suffix, char name[FILES_NAME_BYTES])
{
	name[0] = '\0';
	FindOnly only = { .name = name };
	NTSTATUS status = each_file(game_root, suffix, find_only_found, &only);
	if (!NT_SUCCESS(status))
		return status;
	if (only.found == 1)
		return STATUS_SUCCESS;
	name[0] = '\0';
	return only.found ? STATUS_OBJECT_NAME_COLLISION : STATUS_OBJECT_NAME_NOT_FOUND;
}

// What files_list has found so far: the list, its folder's name, and whether memory ran out.
typedef struct {
	FilesList *list;
	size_t folder_length;
	uint32_t capacity;
	bool short_of_memory;
} Listing;

static void listing_found(void *context, const char *name, uint32_t length)
{
	Listing *const listing = context;
	FilesList *const list = listing->list;
	// "folder/name" must fit a relative name, to be opened later.
	if (listing->folder_length + 1 + length >= FILES_NAME_BYTES) {
		xsdk_log_write("splat: %.*s is skipped: its name is longer than the title takes", (int)length, name);
		return;
	}
	if (list->count == listing->capacity) {
		const uint32_t capacity = listing->capacity ? 2 * listing->capacity : 64;
		char (*const names)[FILES_NAME_BYTES] = realloc(list->names, capacity * sizeof *names);
		if (!names) {
			listing->short_of_memory = true;
			return;
		}
		list->names = names;
		listing->capacity = capacity;
	}
	memcpy(list->names[list->count], name, length);
	list->names[list->count][length] = '\0';
	list->count++;
}

static int by_name(const void *a, const void *b)
{
#ifdef VIEWER_BREAK_ORDER
	// Broken on purpose: case decides, so "Overlap" comes before "one_splat".
	return strcmp(a, b);
#else
	const int order = strcasecmp(a, b);
	return order ? order : strcmp(a, b);
#endif
}

NTSTATUS files_list(const char *folder, const char *suffix, FilesList *list)
{
	*list = (FilesList){ 0 };
	char path[PATH_BYTES];
	game_path(folder, path);
	Listing listing = { .list = list, .folder_length = strlen(folder) };
	NTSTATUS status = each_file(path, suffix, listing_found, &listing);
	if (NT_SUCCESS(status) && listing.short_of_memory) {
		xsdk_log_write("splat: listing %s ran out of memory after %u names: 0x%08X", path, (unsigned)list->count,
			(unsigned)STATUS_NO_MEMORY);
		status = STATUS_NO_MEMORY;
	}
	if (!NT_SUCCESS(status)) {
		files_list_free(list);
		return status;
	}
	if (list->count)
		qsort(list->names, list->count, sizeof *list->names, by_name);
	return STATUS_SUCCESS;
}

void files_list_free(FilesList *list)
{
	free(list->names);
	*list = (FilesList){ 0 };
}

NTSTATUS files_write(const char *name, const void *data, uint32_t bytes)
{
	char path[PATH_BYTES];
	game_path(name, path);
	HANDLE file;
	NTSTATUS status = open_path_for(path, GENERIC_WRITE, FILE_OVERWRITE_IF, FILE_NON_DIRECTORY_FILE, &file);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: NtCreateFile(%s) failed: 0x%08X", path, (unsigned)status);
		return status;
	}
	const uint64_t offset = 0;
	IO_STATUS_BLOCK io = { 0, 0 };
	status = NtWriteFile(file, 0, NULL, NULL, &io, data, bytes, &offset);
	if (NT_SUCCESS(status) && io.information != bytes) {
		xsdk_log_write("splat: NtWriteFile(%s) wrote %u of %u bytes: 0x%08X", path, (unsigned)io.information,
			(unsigned)bytes, (unsigned)STATUS_UNSUCCESSFUL);
		status = STATUS_UNSUCCESSFUL;
	} else if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: NtWriteFile(%s) failed: 0x%08X", path, (unsigned)status);
	}
	close_handle(file, path);
	return status;
}

NTSTATUS files_delete(const char *name)
{
	char path[PATH_BYTES];
	game_path(name, path);
	HANDLE file;
	NTSTATUS status = open_path_for(path, DELETE, FILE_OPEN, FILE_NON_DIRECTORY_FILE, &file);
	if (status == STATUS_OBJECT_NAME_NOT_FOUND)
		return STATUS_SUCCESS;
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: NtCreateFile(%s) failed: 0x%08X", path, (unsigned)status);
		return status;
	}
	const FILE_DISPOSITION_INFORMATION disposition = { .delete_file = 1 };
	IO_STATUS_BLOCK io = { 0, 0 };
	status = NtSetInformationFile(file, &io, &disposition, sizeof disposition, FILE_DISPOSITION_INFORMATION_CLASS);
	if (!NT_SUCCESS(status))
		xsdk_log_write("splat: NtSetInformationFile(%s) to delete it failed: 0x%08X", path, (unsigned)status);
	close_handle(file, path);
	return status;
}

NTSTATUS files_make_folder(const char *folder)
{
	char path[PATH_BYTES];
	game_path(folder, path);
	HANDLE handle;
	const NTSTATUS status = open_path_as(path, FILE_OPEN_IF, FILE_DIRECTORY_FILE, &handle);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: NtCreateFile(%s) failed: 0x%08X", path, (unsigned)status);
		return status;
	}
	close_handle(handle, path);
	return STATUS_SUCCESS;
}

void files_where(const char *folder, char *where, size_t bytes)
{
	// The title's own path, its last part, the .xex, put aside; Aurora's names for the drives where they're known.
	static const struct {
		const char *device;
		const char *name;
	} drives[] = {
		{ "\\Device\\Harddisk0\\Partition1", "Hdd1:" },
		{ "\\Device\\Mass0", "Usb0:" },
		{ "\\Device\\Mass1", "Usb1:" },
		{ "\\Device\\Mass2", "Usb2:" },
	};
	const char *image = ExLoadedImageName ? ExLoadedImageName : "";
	const char *const last = strrchr(image, '\\');
	size_t length = last ? (size_t)(last - image) : 0;
	const char *drive = "";
	for (size_t d = 0; d < sizeof drives / sizeof drives[0]; d++) {
		const size_t device_length = strlen(drives[d].device);
		if (length >= device_length && strncasecmp(image, drives[d].device, device_length) == 0) {
			drive = drives[d].name;
			image += device_length;
			length -= device_length;
			break;
		}
	}
	snprintf(where, bytes, "%s%.*s\\%s", drive, (int)length, image, folder);
	for (char *c = where; *c; c++)
		if (*c == '/')
			*c = '\\';
}
