// The sort: a worker thread puts the Draw records in back-to-front order for the camera, into whichever of two instance
// buffers no queued draw reads, and the drawing thread draws from the latest one done.
//
// The order is by view depth along the camera's forward axis (converter/FORMAT.md, "Drawing rules"), which moving the
// eye never changes: every Splat's depth shifts by the same amount. So the worker sorts again only once the camera has
// turned past a small angle, or when a check needs this camera's exact order.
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

// A finished sort's times, in microseconds.
typedef struct {
	uint64_t sort_us;
	uint64_t copy_us;
} SortTimes;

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
	bool semaphores;
	// The job, written by the drawing thread before it posts request; read by the worker until it posts done.
	float forward[3];
	uint32_t target;
	bool quit;
	// The worker's results, written before it posts done.
	SortTimes times;
	// The fence after the last draw from each buffer, 0 for none; the worker reads them, so they're atomic.
	uint32_t fences[SORT_BUFFERS];
	// Sorts that found their buffer's last draw unfinished, or drawn from while they wrote it; the worker's.
	uint32_t overlapped;
	// The drawing thread's: the buffer drawn (-1 before the first sort is done), whether a sort is under way, and the
	// forward axis of the last asked for.
	int32_t current;
	bool busy;
	bool asked;
	float asked_forward[3];
	uint32_t sorts;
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
// (logged). *took says whether it took in a finished sort, whose times go into *finished.
int32_t sorter_frame(Sorter *sorter, const Camera *camera, bool exact, bool *took, SortTimes *finished);

// On the drawing thread, after the frame's draws from sorter_frame's buffer: the fence that follows them.
void sorter_drawn(Sorter *sorter, uint32_t fence);

// Stops the worker and frees the scratch; safe on a Sorter that didn't open. Gives the sorts run, and how many of them
// found their buffer's last draw unfinished or were drawn from while they wrote it, which should be none.
void sorter_close(Sorter *sorter, uint32_t *sorts, uint32_t *overlapped);

#endif
