// A Scene's load on a worker thread: core_read, which reads the file, checks it and expands its Draw records, runs on
// hardware thread 1 while the drawing thread goes on presenting frames. The drawing thread then calls core_upload, as
// it makes every GPU call. Each call here is the drawing thread's.
#ifndef SPLAT_LOAD_H
#define SPLAT_LOAD_H

#include <stdbool.h>
#include <stdint.h>

#include "core.h"
#include "files.h"
#include "xsdk/kernel.h"

typedef struct {
	HANDLE thread;
	CoreScene *scene;
	char name[FILES_NAME_BYTES];
	CoreProgress progress;
	// Whether the read succeeded, once load_finished has said it's finished.
	bool succeeded;
	CoreFailure failure;
	// Set by the worker, last.
	uint32_t finished;
} Load;

// Starts reading the Scene file name into scene, which holds no Scene and isn't touched until load_finished. A thread
// that can't be started is logged with its status, and returned.
NTSTATUS load_start(Load *load, CoreScene *scene, const char *name);
// Whether the read has finished; once it has, its thread is closed, and load->succeeded and load->failure say how it
// went.
// False for a load not started.
bool load_finished(Load *load);
// Waits for the read to finish, as load_finished then says it has.
void load_wait(Load *load);

#endif
