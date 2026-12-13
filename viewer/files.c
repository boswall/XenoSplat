#include "files.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "xsdk/log.h"

enum {
	PATH_BYTES = FILES_NAME_BYTES + 8,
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

static NTSTATUS open_path(const char *path, uint32_t options, HANDLE *handle)
{
	const ANSI_STRING string = { (uint16_t)strlen(path), (uint16_t)(strlen(path) + 1), path };
	// A drive's name is looked up among the DOS devices (xsdk src/path.c, xsdk_path_attributes).
	const OBJECT_ATTRIBUTES attributes = { OB_DOS_DEVICES, &string, 0 };
	IO_STATUS_BLOCK io = { 0, 0 };
	*handle = 0;
	return NtCreateFile(handle, GENERIC_READ | SYNCHRONIZE, &attributes, &io, NULL, FILE_ATTRIBUTE_NORMAL,
		FILE_SHARE_READ, FILE_OPEN, options | FILE_SYNCHRONOUS_IO_NONALERT);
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
	return "it can't be read";
}

NTSTATUS files_read(const char *name, uint32_t max_bytes, uint8_t **data, uint32_t *bytes)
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
	const uint64_t offset = 0;
	io = (IO_STATUS_BLOCK){ 0, 0 };
	status = size ? NtReadFile(file, 0, NULL, NULL, &io, buffer, size, &offset) : STATUS_SUCCESS;
	if (NT_SUCCESS(status) && io.information != size) {
		status = STATUS_END_OF_FILE;
		xsdk_log_write("splat: NtReadFile(%s) read %u of %u bytes: 0x%08X", path, (unsigned)io.information,
			(unsigned)size, (unsigned)status);
	} else if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: NtReadFile(%s) failed: 0x%08X", path, (unsigned)status);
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

static bool ends_with(const char *name, uint32_t length, const char *suffix)
{
	const size_t suffix_length = strlen(suffix);
	return length >= suffix_length && memcmp(name + length - suffix_length, suffix, suffix_length) == 0;
}

NTSTATUS files_find_only(const char *suffix, char name[FILES_NAME_BYTES])
{
	name[0] = '\0';
	HANDLE directory;
	NTSTATUS status = open_path(game_root, FILE_DIRECTORY_FILE, &directory);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: NtCreateFile(%s) failed: 0x%08X", game_root, (unsigned)status);
		return status;
	}
	static const char star[] = "*";
	const ANSI_STRING pattern = { 1, 2, star };
	uint32_t found = 0;
	for (uint32_t restart = 1;; restart = 0) {
		_Alignas(8) uint8_t entries[1024];
		IO_STATUS_BLOCK io = { 0, 0 };
		status = NtQueryDirectoryFile(directory, 0, NULL, NULL, &io, (FILE_DIRECTORY_INFORMATION *)entries,
			sizeof entries, restart ? &pattern : NULL, restart);
		if (status == STATUS_NO_MORE_FILES || status == STATUS_NO_SUCH_FILE) {
			status = STATUS_SUCCESS;
			break;
		}
		if (!NT_SUCCESS(status)) {
			xsdk_log_write("splat: NtQueryDirectoryFile(%s) failed: 0x%08X", game_root, (unsigned)status);
			break;
		}
		for (uint32_t at = 0;;) {
			const FILE_DIRECTORY_INFORMATION *const entry = (const FILE_DIRECTORY_INFORMATION *)(entries + at);
			const uint32_t length = entry->file_name_length;
			if (!(entry->attributes & FILE_ATTRIBUTE_DIRECTORY) && length < FILES_NAME_BYTES &&
				ends_with(entry->file_name, length, suffix)) {
				if (found++ == 0) {
					memcpy(name, entry->file_name, length);
					name[length] = '\0';
				}
			}
			if (!entry->next_entry_offset)
				break;
			at += entry->next_entry_offset;
		}
	}
	close_handle(directory, game_root);
	if (!NT_SUCCESS(status))
		return status;
	if (found == 1)
		return STATUS_SUCCESS;
	name[0] = '\0';
	return found ? STATUS_OBJECT_NAME_COLLISION : STATUS_OBJECT_NAME_NOT_FOUND;
}
