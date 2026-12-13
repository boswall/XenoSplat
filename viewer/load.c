#include "load.h"

#include <stdio.h>
#include <string.h>

#include "xsdk/log.h"
#include "xsdk/thread.h"

enum {
	// The drawing thread has hardware thread 0 and the sort's workers 2 and up (sort.h).
	LOAD_HARDWARE_THREAD = 1,
};

static uint32_t read_scene(void *context)
{
	Load *const load = context;
	load->succeeded = core_read(load->scene, load->name, &load->progress, &load->failure);
	__atomic_store_n(&load->finished, 1, __ATOMIC_RELEASE);
	return 0;
}

NTSTATUS load_start(Load *load, CoreScene *scene, const char *name)
{
	memset(load, 0, sizeof *load);
	load->scene = scene;
	snprintf(load->name, sizeof load->name, "%s", name);
	const NTSTATUS status = xsdk_thread_create_on(&load->thread, 0, read_scene, load, LOAD_HARDWARE_THREAD);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: xsdk_thread_create_on for %s's load failed: 0x%08X", name, (unsigned)status);
		load->thread = 0;
	}
	return status;
}

// Ends the finished read's thread.
static void close_thread(Load *load)
{
	NTSTATUS status = NtWaitForSingleObjectEx(load->thread, USER_MODE, 0, NULL);
	if (!NT_SUCCESS(status))
		xsdk_log_write("splat: NtWaitForSingleObjectEx on %s's load failed: 0x%08X", load->name, (unsigned)status);
	status = NtClose(load->thread);
	if (!NT_SUCCESS(status))
		xsdk_log_write("splat: NtClose of %s's load failed: 0x%08X", load->name, (unsigned)status);
	load->thread = 0;
}

bool load_finished(Load *load)
{
	if (!load->thread)
		return __atomic_load_n(&load->finished, __ATOMIC_ACQUIRE) != 0;
	if (!__atomic_load_n(&load->finished, __ATOMIC_ACQUIRE))
		return false;
	close_thread(load);
	return true;
}

void load_wait(Load *load)
{
	if (load->thread)
		close_thread(load);
}
