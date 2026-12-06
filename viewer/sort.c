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
	// A Draw record as AltiVec moves it: two 16-byte vectors.
	RECORD_VECTORS = DRAW_RECORD_BYTES / 16,
};

// The camera turns this far, radians, before the order is sorted again: about 0.1 degrees. Splats whose order a smaller
// turn swaps lie at nearly one depth, where either order looks the same.
static const float turn_threshold = 1.75e-3f;

typedef __vector unsigned int Quad;

static uint32_t load_fence(const Sorter *sorter, uint32_t buffer)
{
	return __atomic_load_n(&sorter->fences[buffer], __ATOMIC_ACQUIRE);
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
		const float depth =
			sorter->forward[0] * position[0] + sorter->forward[1] * position[1] + sorter->forward[2] * position[2];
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

// The records in sorted order into the target buffer, a vector store at a time to 16-byte aligned GPU memory, which
// write-combined memory takes (xsdk docs/PITFALLS.md); then a barrier, so the stores have landed before done is posted.
static void copy_records(Sorter *sorter)
{
	const Quad *const in = (const Quad *)sorter->records;
	Quad *const out = (Quad *)(uintptr_t)sorter->buffers[sorter->target];
	for (uint32_t i = 0; i < sorter->count; i++) {
		const Quad *const record = in + sorter->order[i] * RECORD_VECTORS;
		const Quad first = vec_ld(0, record);
		const Quad second = vec_ld(16, record);
		vec_st(first, 0, out + i * RECORD_VECTORS);
		vec_st(second, 16, out + i * RECORD_VECTORS);
	}
	__sync_synchronize();
}

static void sort_job(Sorter *sorter)
{
	// The buffer's last draw must be done before the worker writes it, and nothing may draw from it until it's done.
	const uint32_t fence = load_fence(sorter, sorter->target);
	const bool drawing = fence && !xsdk_gpu_fence_done(fence);
	uint64_t start_us = 0;
	uint64_t sorted_us = 0;
	uint64_t copied_us = 0;
	perf_now_us(&start_us);
	make_keys(sorter);
	sort_keys(sorter);
	perf_now_us(&sorted_us);
	copy_records(sorter);
	perf_now_us(&copied_us);
	if (drawing || load_fence(sorter, sorter->target) != fence)
		sorter->overlapped++;
	sorter->times = (SortTimes){ .sort_us = sorted_us - start_us, .copy_us = copied_us - sorted_us };
}

static void wait_semaphore(sem_t *semaphore)
{
	while (sem_wait(semaphore) != 0 && errno == EINTR) {
	}
}

static uint32_t worker(void *context)
{
	Sorter *const sorter = context;
	for (;;) {
		wait_semaphore(&sorter->request);
		if (sorter->quit)
			break;
		sort_job(sorter);
		sem_post(&sorter->done);
	}
	return 0;
}

NTSTATUS sorter_open(Sorter *sorter, const uint32_t *records, uint32_t count, volatile uint32_t *buffers[SORT_BUFFERS])
{
	memset(sorter, 0, sizeof *sorter);
	sorter->records = records;
	sorter->count = count;
	sorter->current = -1;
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
	if (sem_init(&sorter->request, 0, 0) != 0) {
		xsdk_log_write("splat: sem_init failed: errno %d: 0x%08X", errno, (unsigned)STATUS_UNSUCCESSFUL);
		return STATUS_UNSUCCESSFUL;
	}
	if (sem_init(&sorter->done, 0, 0) != 0) {
		xsdk_log_write("splat: sem_init failed: errno %d: 0x%08X", errno, (unsigned)STATUS_UNSUCCESSFUL);
		sem_destroy(&sorter->request);
		return STATUS_UNSUCCESSFUL;
	}
	sorter->semaphores = true;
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

// Takes in the finished sort: its buffer is drawn from now on, once the GPU's caches drop what they held of it.
static void take(Sorter *sorter, bool *took, SortTimes *finished)
{
	sorter->busy = false;
	sorter->current = (int32_t)sorter->target;
	sorter->sorts++;
	*took = true;
	*finished = sorter->times;
	xsdk_gpu_invalidate(xsdk_gpu_address(sorter->buffers[sorter->target]), sorter->count * DRAW_RECORD_BYTES);
}

// Asks the worker to sort for forward into the buffer not drawn from, once the GPU has finished its last draw from it:
// waiting for that if wait, else leaving the ask for a later frame. Returns whether it asked.
static bool ask(Sorter *sorter, const float forward[3], bool wait)
{
#ifdef VIEWER_BREAK_FENCE
	// Broken on purpose: one buffer, rewritten while the drawing thread goes on drawing from it.
	(void)wait;
	const uint32_t target = sorter->current < 0 ? 0 : (uint32_t)sorter->current;
#else
	const uint32_t target = sorter->current < 0 ? 0 : 1 - (uint32_t)sorter->current;
	const uint32_t fence = sorter->fences[target];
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
	memcpy(sorter->forward, forward, sizeof sorter->forward);
	memcpy(sorter->asked_forward, forward, sizeof sorter->asked_forward);
	sorter->target = target;
	sorter->asked = true;
	sorter->busy = true;
	sem_post(&sorter->request);
	return true;
}

int32_t sorter_frame(Sorter *sorter, const Camera *camera, bool exact, bool *took, SortTimes *finished)
{
	*took = false;
	if (!sorter->thread)
		return -1;
	if (sorter->busy && sem_trywait(&sorter->done) == 0)
		take(sorter, took, finished);
	float forward[3];
	forward_of(camera, forward);
	const float along = sorter->asked_forward[0] * forward[0] + sorter->asked_forward[1] * forward[1] +
		sorter->asked_forward[2] * forward[2];
	const bool same = sorter->asked && memcmp(forward, sorter->asked_forward, sizeof forward) == 0;
	const bool turned = !sorter->asked || along < cosf(turn_threshold);
	// With exact, the order must be this camera's: sort for it unless the last ask was for it.
	if (!sorter->busy && (turned || (exact && !same)))
		ask(sorter, forward, exact || sorter->current < 0);
	// Nothing to draw yet, or a check that needs this camera's order: wait for the sort under way.
	if (sorter->busy && (sorter->current < 0 || exact)) {
		wait_semaphore(&sorter->done);
		take(sorter, took, finished);
		// A sort that began before this camera's ask was for another forward axis; sort again, for this one.
		if (exact && memcmp(forward, sorter->asked_forward, sizeof forward) != 0 && ask(sorter, forward, true)) {
			wait_semaphore(&sorter->done);
			take(sorter, took, finished);
		}
	}
	if (sorter->current < 0)
		xsdk_log_write("splat: no sorted order to draw");
	return sorter->current;
}

void sorter_drawn(Sorter *sorter, uint32_t fence)
{
	if (sorter->current >= 0)
		__atomic_store_n(&sorter->fences[sorter->current], fence, __ATOMIC_RELEASE);
}

void sorter_close(Sorter *sorter, uint32_t *sorts, uint32_t *overlapped)
{
	if (sorter->thread) {
		if (sorter->busy)
			wait_semaphore(&sorter->done);
		sorter->quit = true;
		sem_post(&sorter->request);
		const NTSTATUS status = NtWaitForSingleObjectEx(sorter->thread, USER_MODE, 0, NULL);
		if (!NT_SUCCESS(status))
			xsdk_log_write("splat: NtWaitForSingleObjectEx on the sort's thread failed: 0x%08X", (unsigned)status);
		NtClose(sorter->thread);
		sorter->thread = 0;
	}
	if (sorter->semaphores) {
		sem_destroy(&sorter->request);
		sem_destroy(&sorter->done);
		sorter->semaphores = false;
	}
	free(sorter->depths);
	free(sorter->keys);
	free(sorter->order);
	free(sorter->spare);
	sorter->depths = NULL;
	sorter->keys = NULL;
	sorter->order = NULL;
	sorter->spare = NULL;
	*sorts = sorter->sorts;
	*overlapped = sorter->overlapped;
}
