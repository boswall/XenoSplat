#include "sort.h"

#include <altivec.h>
#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "perf.h"
#include "scene.h"
#include "xsdk/gpu.h"
#include "xsdk/log.h"
#include "xsdk/thread.h"

enum {
	FENCE_TIMEOUT_MS = 1000,
	KEY_BITS = 16,
	RADIX_BITS = 8,
	RADIX = 1 << RADIX_BITS,
	// A Draw record as AltiVec moves it, 16 bytes a vector.
	RECORD_VECTORS = DRAW_RECORD_BYTES / 16,
};

_Static_assert(DRAW_RECORD_BYTES % 16 == 0, "a Draw record is whole vectors");

// The camera turns this far, radians, before the order is sorted again: about 0.1 degrees. Splats whose order a smaller
// turn swaps lie at nearly one depth, where either order looks the same.
static const float turn_threshold = 1.75e-3f;

typedef __vector unsigned int Quad;

static float dot3(const float a[3], const float b[3])
{
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static uint32_t load_fence(const Sorter *sorter, uint32_t buffer)
{
	return __atomic_load_n(&sorter->fences[buffer], __ATOMIC_ACQUIRE);
}

// Waits on a semaphore; false, logged, if sem_wait fails other than by an interruption.
static bool wait_semaphore(sem_t *semaphore, const char *which)
{
	while (sem_wait(semaphore) != 0) {
		if (errno != EINTR) {
			xsdk_log_write("splat: sem_wait on the sort's %s failed: errno %d: 0x%08X", which, errno,
				(unsigned)STATUS_UNSUCCESSFUL);
			return false;
		}
	}
	return true;
}

static bool post_semaphore(sem_t *semaphore, const char *which)
{
	if (sem_post(semaphore) == 0)
		return true;
	xsdk_log_write(
		"splat: sem_post on the sort's %s failed: errno %d: 0x%08X", which, errno, (unsigned)STATUS_UNSUCCESSFUL);
	return false;
}

static void destroy_semaphore(sem_t *semaphore, const char *which)
{
	if (sem_destroy(semaphore) != 0)
		xsdk_log_write("splat: sem_destroy on the sort's %s failed: errno %d: 0x%08X", which, errno,
			(unsigned)STATUS_UNSUCCESSFUL);
}

// Each Splat's depth along forward, and its 16-bit key, farthest first: 0 for the farthest, 65535 for the nearest, so
// that sorting the keys up gives back to front. Equal depths give equal keys, which the radix sort keeps in the file's
// order, as the Reference renderer does.
static void make_keys(Sorter *sorter)
{
	const uint32_t count = sorter->count;
	float nearest = INFINITY;
	float farthest = -INFINITY;
	for (uint32_t s = 0; s < count; s++) {
		float position[3];
		memcpy(position, sorter->records + s * DRAW_RECORD_WORDS + DRAW_POSITION_OFFSET / 4, sizeof position);
		const float depth = dot3(sorter->forward, position);
		sorter->depths[s] = depth;
		nearest = fminf(nearest, depth);
		farthest = fmaxf(farthest, depth);
	}
	const float range = farthest - nearest;
	const float scale = range > 0.0f ? (float)((1 << KEY_BITS) - 1) / range : 0.0f;
	for (uint32_t s = 0; s < count; s++) {
#ifdef VIEWER_BREAK_SORT
		// Broken on purpose: front to back.
		sorter->keys[s] = (uint16_t)((sorter->depths[s] - nearest) * scale);
#else
		sorter->keys[s] = (uint16_t)((farthest - sorter->depths[s]) * scale);
#endif
	}
}

// The indices of the records in order of their keys, least first, equal keys in the file's order: a radix sort, a byte
// a pass, each pass stable. Leaves them in sorter->order.
static void sort_keys(Sorter *sorter)
{
	const uint32_t count = sorter->count;
	uint32_t *from = sorter->order;
	uint32_t *to = sorter->spare;
	for (uint32_t s = 0; s < count; s++)
		from[s] = s;
	for (uint32_t shift = 0; shift < KEY_BITS; shift += RADIX_BITS) {
		uint32_t starts[RADIX] = { 0 };
		for (uint32_t s = 0; s < count; s++)
			starts[sorter->keys[s] >> shift & (RADIX - 1)]++;
		uint32_t total = 0;
		for (uint32_t digit = 0; digit < RADIX; digit++) {
			const uint32_t n = starts[digit];
			starts[digit] = total;
			total += n;
		}
		for (uint32_t i = 0; i < count; i++) {
			const uint32_t s = from[i];
			to[starts[sorter->keys[s] >> shift & (RADIX - 1)]++] = s;
		}
		uint32_t *const swap = from;
		from = to;
		to = swap;
	}
	// An even number of passes ends back in sorter->order.
	_Static_assert(KEY_BITS / RADIX_BITS % 2 == 0, "the passes end in sorter->order");
}

// The records in sorted order into the buffer being filled, a vector store at a time to 16-byte aligned GPU memory,
// which write-combined memory takes (xsdk docs/PITFALLS.md); then a barrier, so the stores have landed before done is
// posted.
static void copy_records(Sorter *sorter)
{
	const Quad *const in = (const Quad *)sorter->records;
	Quad *const out = (Quad *)(uintptr_t)sorter->buffers[sorter->filling];
	for (uint32_t i = 0; i < sorter->count; i++) {
		const Quad *const record = in + sorter->order[i] * RECORD_VECTORS;
		for (uint32_t v = 0; v < RECORD_VECTORS; v++)
			vec_st(vec_ld(0, record + v), 0, out + i * RECORD_VECTORS + v);
	}
	__sync_synchronize();
}

static void sort_job(Sorter *sorter)
{
	// The buffer's last draw must be done before the worker writes it, and nothing may draw from it until it's done.
	// xsdk_gpu_fence_done only reads the word the GPU writes each fence's number to, which is why it's safe in the
	// graphics interrupt callback (xsdk gpu.h) and here, off the drawing thread; the worker makes no other GPU call.
	const uint32_t fence = load_fence(sorter, sorter->filling);
	const bool still_drawn = fence && !xsdk_gpu_fence_done(fence);
	uint64_t start_us = 0;
	uint64_t sorted_us = 0;
	uint64_t copied_us = 0;
	perf_now_us(&start_us);
	make_keys(sorter);
	sort_keys(sorter);
	perf_now_us(&sorted_us);
	copy_records(sorter);
	perf_now_us(&copied_us);
	if (still_drawn || load_fence(sorter, sorter->filling) != fence)
		sorter->overlapped++;
	sorter->result = (SortTaken){ .taken = true, .sort_us = sorted_us - start_us, .copy_us = copied_us - sorted_us };
}

// The worker: a sort for each request, until quit or a semaphore fails.
static uint32_t worker(void *context)
{
	Sorter *const sorter = context;
	while (wait_semaphore(&sorter->request, "request") && !sorter->quit) {
		sort_job(sorter);
		if (!post_semaphore(&sorter->done, "done"))
			break;
	}
	return 0;
}

NTSTATUS sorter_open(Sorter *sorter, const uint32_t *records, uint32_t count, volatile uint32_t *buffers[SORT_BUFFERS])
{
	memset(sorter, 0, sizeof *sorter);
	sorter->records = records;
	sorter->count = count;
	sorter->drawing = -1;
	for (uint32_t b = 0; b < SORT_BUFFERS; b++)
		sorter->buffers[b] = buffers[b];
	// At least one of each, so that an empty Scene's scratch isn't NULL.
	const size_t n = count ? count : 1;
	sorter->depths = malloc(n * sizeof *sorter->depths);
	sorter->keys = malloc(n * sizeof *sorter->keys);
	sorter->order = malloc(n * sizeof *sorter->order);
	sorter->spare = malloc(n * sizeof *sorter->spare);
	if (!sorter->depths || !sorter->keys || !sorter->order || !sorter->spare) {
		xsdk_log_write("splat: the sort's scratch for %u Splats couldn't be had: 0x%08X", (unsigned)count,
			(unsigned)STATUS_NO_MEMORY);
		return STATUS_NO_MEMORY;
	}
	const bool request_made = sem_init(&sorter->request, 0, 0) == 0;
	if (!request_made || sem_init(&sorter->done, 0, 0) != 0) {
		xsdk_log_write("splat: sem_init for the sort failed: errno %d: 0x%08X", errno, (unsigned)STATUS_UNSUCCESSFUL);
		if (request_made)
			destroy_semaphore(&sorter->request, "request");
		return STATUS_UNSUCCESSFUL;
	}
	sorter->semaphores_made = true;
	const NTSTATUS status = xsdk_thread_create_on(&sorter->thread, 0, worker, sorter, SORT_HARDWARE_THREAD);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: xsdk_thread_create_on for the sort failed: 0x%08X", (unsigned)status);
		sorter->thread = 0;
		return status;
	}
	return STATUS_SUCCESS;
}

static void forward_of(const Camera *camera, float forward[3])
{
	float length = 0.0f;
	for (uint32_t i = 0; i < 3; i++) {
		forward[i] = camera->target[i] - camera->eye[i];
		length += forward[i] * forward[i];
	}
	length = sqrtf(length);
	for (uint32_t i = 0; i < 3; i++)
		forward[i] = length > 0.0f ? forward[i] / length : 0.0f;
}

// Takes in the sort under way once the worker says it's done, waiting for that if wait: its buffer is drawn from now
// on, once the GPU's caches drop what they held of it. False if it isn't done, or the wait failed (logged).
static bool take_finished(Sorter *sorter, bool wait, SortTaken *taken)
{
	if (wait ? !wait_semaphore(&sorter->done, "done") : sem_trywait(&sorter->done) != 0)
		return false;
	sorter->busy = false;
	sorter->drawing = (int32_t)sorter->filling;
	sorter->sorts++;
	*taken = sorter->result;
	xsdk_gpu_invalidate(xsdk_gpu_address(sorter->buffers[sorter->filling]), sorter->count * DRAW_RECORD_BYTES);
	return true;
}

// Asks the worker to sort along forward into the buffer not drawn from, once the GPU has finished its last draw from it:
// waiting for that if wait, else leaving the ask for a later frame. Counts an ask for the axis the last ask was for,
// which a still camera would cause. Returns whether it asked.
static bool ask_for_sort(Sorter *sorter, const float forward[3], bool wait)
{
#ifdef VIEWER_BREAK_FENCE
	// Broken on purpose: one buffer, rewritten while the drawing thread goes on drawing from it.
	(void)wait;
	const uint32_t filling = sorter->drawing < 0 ? 0 : (uint32_t)sorter->drawing;
#else
	const uint32_t filling = sorter->drawing < 0 ? 0 : 1 - (uint32_t)sorter->drawing;
	const uint32_t fence = load_fence(sorter, filling);
	if (fence && !xsdk_gpu_fence_done(fence)) {
		if (!wait)
			return false;
		const NTSTATUS status = xsdk_gpu_wait(fence, FENCE_TIMEOUT_MS);
		if (!NT_SUCCESS(status)) {
			xsdk_log_write("splat: xsdk_gpu_wait for an instance buffer's last draw failed: 0x%08X", (unsigned)status);
			return false;
		}
	}
#endif
	if (sorter->asked && memcmp(forward, sorter->asked_forward, sizeof sorter->asked_forward) == 0)
		sorter->repeated++;
	memcpy(sorter->forward, forward, sizeof sorter->forward);
	memcpy(sorter->asked_forward, forward, sizeof sorter->asked_forward);
	sorter->filling = filling;
	sorter->asked = true;
	if (!post_semaphore(&sorter->request, "request"))
		return false;
	sorter->busy = true;
	return true;
}

// Whether the camera's forward axis calls for a sort: none asked for yet, or turned past the threshold since the last
// ask, or, with exact, any different from it.
static bool wants_sort(const Sorter *sorter, const float forward[3], bool exact)
{
	if (!sorter->asked)
		return true;
#if defined(VIEWER_BREAK_FOLLOW)
	// Broken on purpose: the first order, whatever the camera does after it.
	(void)forward;
	(void)exact;
	(void)turn_threshold;
	return false;
#elif defined(VIEWER_BREAK_STILL)
	// Broken on purpose: a sort every frame, the camera still or not.
	(void)forward;
	(void)exact;
	(void)turn_threshold;
	return true;
#else
	if (exact)
		return memcmp(forward, sorter->asked_forward, sizeof sorter->asked_forward) != 0;
	return dot3(forward, sorter->asked_forward) < cosf(turn_threshold);
#endif
}

int32_t sorter_frame(Sorter *sorter, const Camera *camera, bool exact, SortTaken *taken)
{
	*taken = (SortTaken){ 0 };
	if (!sorter->thread)
		return -1;
	if (sorter->busy)
		take_finished(sorter, false, taken);
	float forward[3];
	forward_of(camera, forward);
	if (!sorter->busy && wants_sort(sorter, forward, exact))
		ask_for_sort(sorter, forward, exact || sorter->drawing < 0);
	// Nothing to draw yet, or a check that needs this camera's order: wait for the sort under way. One that began before
	// this camera's ask was along another axis, so it's followed by one along this camera's.
	if (sorter->busy && (sorter->drawing < 0 || exact) && take_finished(sorter, true, taken) && exact &&
		wants_sort(sorter, forward, true) && ask_for_sort(sorter, forward, true))
		take_finished(sorter, true, taken);
	if (sorter->drawing < 0)
		xsdk_log_write("splat: no sorted order to draw");
	return sorter->drawing;
}

void sorter_drawn(Sorter *sorter, uint32_t fence)
{
	if (sorter->drawing >= 0)
		__atomic_store_n(&sorter->fences[sorter->drawing], fence, __ATOMIC_RELEASE);
}

SortCounts sorter_close(Sorter *sorter)
{
	if (sorter->thread) {
		SortTaken ignored;
		if (sorter->busy)
			take_finished(sorter, true, &ignored);
		sorter->quit = true;
		if (post_semaphore(&sorter->request, "request")) {
			const NTSTATUS status = NtWaitForSingleObjectEx(sorter->thread, USER_MODE, 0, NULL);
			if (!NT_SUCCESS(status))
				xsdk_log_write("splat: NtWaitForSingleObjectEx on the sort's thread failed: 0x%08X", (unsigned)status);
		}
		const NTSTATUS status = NtClose(sorter->thread);
		if (!NT_SUCCESS(status))
			xsdk_log_write("splat: NtClose of the sort's thread failed: 0x%08X", (unsigned)status);
		sorter->thread = 0;
	}
	if (sorter->semaphores_made) {
		destroy_semaphore(&sorter->request, "request");
		destroy_semaphore(&sorter->done, "done");
		sorter->semaphores_made = false;
	}
	free(sorter->depths);
	free(sorter->keys);
	free(sorter->order);
	free(sorter->spare);
	sorter->depths = NULL;
	sorter->keys = NULL;
	sorter->order = NULL;
	sorter->spare = NULL;
	return (SortCounts){ .sorts = sorter->sorts, .overlapped = sorter->overlapped, .repeated = sorter->repeated };
}
