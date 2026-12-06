// The sort: a worker thread puts the Draw records in back-to-front order for the camera, into whichever of two instance
// buffers no queued draw reads, and the drawing thread draws from the latest one done.
//
// The order is by view depth along the camera's forward axis (converter/FORMAT.md, "Drawing rules"), which moving the
// eye never changes: every Splat's depth shifts by the same amount. So the worker sorts again only once the camera has
// turned past a small angle, or when a check needs this camera's exact order; never for a forward axis it has just
// sorted for, so that a still camera costs no sorts.
//
// The drawing thread hands the worker a job through the request semaphore and takes the result back through done; the
// spec's "event" is these semaphores (xsdk docs/GUIDE.md, "Threads and where they run").
#ifndef SPLAT_SORT_H
#define SPLAT_SORT_H

#include <semaphore.h>
#include <stdbool.h>
#include <stdint.h>

#include "camera.h"
#include "xsdk/kernel.h"

enum {
	SORT_BUFFERS = 2,
	// The hardware thread the worker runs on: off the drawing thread's core (spec, "Threads").
	SORT_HARDWARE_THREAD = 2,
};

// What sorter_frame took in: whether a finished sort, and if so its times on the worker, in microseconds.
typedef struct {
	bool taken;
	uint64_t sort_us;
	uint64_t copy_us;
} SortTaken;

typedef struct {
	// The Draw records in the Scene file's order, 16-byte aligned, and the instance buffers they're copied into, each
	// 16-byte aligned GPU memory with room for all of them.
	const uint32_t *records;
	uint32_t count;
	volatile uint32_t *buffers[SORT_BUFFERS];
	// The worker, and the semaphores the drawing thread asks for a sort and the worker says it's done with.
	HANDLE thread;
	sem_t request;
	sem_t done;
	bool semaphores_made;
	// The job, written by the drawing thread before it posts request, read by the worker until it posts done: the
	// forward axis to sort along and the buffer to fill.
	float forward[3];
	uint32_t filling;
	bool quit;
	// The worker's result, written before it posts done.
	SortTaken result;
	// The fence after the last draw from each buffer, 0 for none; the drawing thread writes them and the worker reads
	// them, so they're atomic.
	uint32_t fences[SORT_BUFFERS];
	// Sorts that found their buffer's last draw unfinished, or drawn from while they wrote it: the worker's count.
	uint32_t overlapped;
	// The rest is the drawing thread's: the buffer it draws from (-1 before the first sort is done), whether a sort is
	// under way, the forward axis last asked for, the sorts taken in, and the asks for an axis already asked for.
	int32_t drawing;
	bool busy;
	bool asked;
	float asked_forward[3];
	uint32_t sorts;
	uint32_t repeated;
	// The worker's scratch: depths, 16-bit keys and two lists of indices for the radix sort's passes.
	float *depths;
	uint16_t *keys;
	uint32_t *order;
	uint32_t *spare;
} Sorter;

// Starts the worker over records (count Draw records, 16-byte aligned, kept until sorter_close) and the buffers. Failures
// are logged with their status.
NTSTATUS sorter_open(Sorter *sorter, const uint32_t *records, uint32_t count, volatile uint32_t *buffers[SORT_BUFFERS]);

// On the drawing thread, before a frame's draws: takes in a finished sort, invalidating its buffer for the GPU, and asks
// for another if the camera has turned past the threshold since the last. Waits while there's no order to draw yet,
// and, with exact, until the order drawn is this camera's. Returns the buffer to draw, or -1 if none could be had
// (logged), and what it took in.
int32_t sorter_frame(Sorter *sorter, const Camera *camera, bool exact, SortTaken *taken);

// On the drawing thread, after the frame's draws from sorter_frame's buffer: the fence that follows them.
void sorter_drawn(Sorter *sorter, uint32_t fence);

// What the sorts did, for the checks once the title ends.
typedef struct {
	// Sorts taken in.
	uint32_t sorts;
	// Sorts that found their buffer's last draw unfinished or were drawn from while they wrote it: none should.
	uint32_t overlapped;
	// Sorts asked for a forward axis the last ask was already for, as a still camera would cause: none should.
	uint32_t repeated;
} SortCounts;

// Stops the worker and frees the scratch; safe on a Sorter that didn't open. Gives what the sorts did.
SortCounts sorter_close(Sorter *sorter);

#endif
