// The sort: worker threads put the visible Splats' Draw records in back-to-front order for the camera, into whichever
// of two instance buffers no queued draw reads, and the drawing thread draws from the latest one done.
//
// The drawing thread culls the Chunks each frame (cull.h). The order is by view depth along the camera's forward axis
// (converter/FORMAT.md, "Drawing rules"), which moving the eye never changes: every Splat's depth shifts by the same
// amount. So it asks for a sort only once the camera has turned past a small angle, or the Chunks it can see have
// changed, or a check needs this camera's exact order; never for an axis and Chunks it has just sorted for, so that a
// still camera costs no sorts.
//
// SORT_WORKERS workers, on hardware threads 2 and up (spec, "Threads"), each take an equal slice of the visible Splats:
// each makes its slice's keys, the workers run a radix sort together, a byte a pass, and each copies its slice of the
// sorted order into the buffer. The drawing thread starts them through each worker's semaphore and takes the result
// back through done; the spec's "event" is these semaphores (xsdk docs/GUIDE.md, "Threads and where they run").
#ifndef SPLAT_SORT_H
#define SPLAT_SORT_H

#include <semaphore.h>
#include <stdbool.h>
#include <stdint.h>

#include "camera.h"
#include "cull.h"
#include "xsdk/kernel.h"

// The workers: 4 unless the build says otherwise (viewer/CMakeLists.txt, VIEWER_SORT_WORKERS), so that a build with one
// can be timed against them.
#ifndef VIEWER_SORT_WORKERS
#define VIEWER_SORT_WORKERS 4
#endif

enum {
	SORT_BUFFERS = 2,
	SORT_WORKERS = VIEWER_SORT_WORKERS,
	// The first worker's hardware thread, off the drawing thread's core; hardware thread 1 stays idle (spec, "Threads").
	SORT_FIRST_HARDWARE_THREAD = 2,
	// The radix sort's digit: a byte.
	SORT_RADIX = 256,
};

_Static_assert(SORT_WORKERS >= 1 && SORT_FIRST_HARDWARE_THREAD + SORT_WORKERS <= 6, "workers fit hardware threads 2-5");

// What sorter_frame took in: whether a finished sort, and if so its times on the workers, in microseconds: making the
// keys and sorting them, then copying the records, each from the first worker's start to the last worker's end.
typedef struct {
	bool taken;
	uint64_t sort_us;
	uint64_t copy_us;
} SortTaken;

typedef struct Sorter Sorter;

// One worker: its thread, the semaphore that starts its slice of a sort and lets it past each step the workers take
// together, and its slice's count of each digit in the pass under way.
typedef struct {
	Sorter *sorter;
	uint32_t index;
	HANDLE thread;
	sem_t go;
	bool go_made;
	uint32_t digits[SORT_RADIX];
} SortWorker;

struct Sorter {
	// The Draw records in the Scene file's order, 16-byte aligned, and the instance buffers they're copied into, each
	// 16-byte aligned GPU memory with room for all of them.
	const uint32_t *records;
	uint32_t count;
	volatile uint32_t *buffers[SORT_BUFFERS];
	// The Chunks: their boxes, and the Splats in each but the last.
	const ChunkBox *boxes;
	uint32_t chunk_count;
	uint32_t chunk_size;
	// The Chunks the last frame's camera can see.
	uint32_t chunks_visible;
	SortWorker workers[SORT_WORKERS];
	bool started;
	sem_t done;
	bool done_made;
	// The job, written by the drawing thread before it starts the workers, read by them until the last posts done: the
	// forward axis to sort along, the buffer to fill, the visible Chunks in the file's order with the place in the
	// sorted list each one's Splats start at, the visible Splats, and the nearest and farthest depth along forward any
	// of them can have.
	float forward[3];
	uint32_t filling;
	uint32_t *job_chunks;
	uint32_t *job_starts;
	uint32_t job_chunk_count;
	uint32_t job_splats;
	float nearest;
	float farthest;
	bool quit;
	// Set once a semaphore has failed, by whichever thread saw it: a worker may then be left waiting, so no more sorts
	// are asked for, and sorter_close leaves the workers, their semaphores and their scratch alone (AGENTS.md: nothing
	// a thread may still wait on is destroyed). Atomic.
	bool stuck;
	// The workers' shared state during a job: those that have reached the step they take together, those still
	// running, whether the buffer's last draw was unfinished when the job began, and the first worker's times.
	uint32_t arrived;
	uint32_t running;
	bool still_drawn;
	uint64_t start_us;
	uint64_t sorted_us;
	// The workers' result, written before the last posts done.
	SortTaken result;
	// The fence after the last draw from each buffer, 0 for none; the drawing thread writes them and the workers read
	// them, so they're atomic.
	uint32_t fences[SORT_BUFFERS];
	// Sorts that found their buffer's last draw unfinished, or drawn from while they wrote it: the workers' count.
	uint32_t overlapped;
	// The rest is the drawing thread's: the buffer it draws from (-1 before the first sort is done) and the Splats in
	// each buffer, whether a sort is under way, the Chunks this frame can see (cull.h) and those and the forward axis
	// last asked for, the sorts taken in, and the asks for an axis and Chunks already asked for.
	int32_t drawing;
	uint32_t buffer_splats[SORT_BUFFERS];
	bool busy;
	bool *visible;
	bool *asked_visible;
	bool asked;
	float asked_forward[3];
	uint32_t sorts;
	uint32_t repeated;
	// The workers' scratch: two lists of indices for the radix sort's passes, and the 16-bit key of each Splat in them,
	// at the same place, so that each pass reads its keys in order rather than all over.
	uint32_t *keys;
	uint32_t *spare_keys;
	uint32_t *order;
	uint32_t *spare;
};

// Starts the workers over records (count Draw records, 16-byte aligned, kept until sorter_close), the Chunks' boxes
// (chunk_count of them, chunk_size Splats in each but the last, kept until sorter_close) and the buffers. Failures are
// logged with their status.
NTSTATUS sorter_open(Sorter *sorter, const uint32_t *records, uint32_t count, const ChunkBox *boxes,
	uint32_t chunk_count, uint32_t chunk_size, volatile uint32_t *buffers[SORT_BUFFERS]);

// On the drawing thread, before a frame's draws: culls the Chunks for camera, takes in a finished sort, invalidating
// its buffer for the GPU, and asks for another if the camera has turned past the threshold or sees other Chunks since
// the last. Waits while there's no order to draw yet, and, with exact, until the order drawn is this camera's. Returns
// the buffer to draw and in splats the Splats in it, or -1 if none could be had (logged), and what it took in.
int32_t sorter_frame(Sorter *sorter, const Camera *camera, bool exact, uint32_t *splats, SortTaken *taken);

// On the drawing thread, after the frame's draws from sorter_frame's buffer: the fence that follows them.
void sorter_drawn(Sorter *sorter, uint32_t fence);

// What the sorts did, for the checks once the title ends.
typedef struct {
	// Sorts taken in.
	uint32_t sorts;
	// Sorts that found their buffer's last draw unfinished or were drawn from while they wrote it: none should.
	uint32_t overlapped;
	// Sorts asked for the axis and Chunks the last ask was already for, as a still camera would cause: none should.
	uint32_t repeated;
	// A semaphore failed, so the workers were left as they were: they may still read the records, boxes and buffers,
	// and the Sorter itself, so none of them may be freed or reused.
	bool stuck;
} SortCounts;

// Stops the workers and frees the scratch; safe on a Sorter that didn't open, and to call again. Gives what the sorts
// did.
SortCounts sorter_close(Sorter *sorter);
// Adds what more sorts did to sorts: counts summed, stuck if either was.
void sort_counts_add(SortCounts *sorts, SortCounts more);

#endif
