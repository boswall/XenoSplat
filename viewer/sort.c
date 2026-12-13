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
	// A Draw record as AltiVec moves it, 16 bytes a vector.
	RECORD_VECTORS = DRAW_RECORD_BYTES / 16,
	// How many records ahead the copy fetches into the cache.
	PREFETCH_AHEAD = 8,
};

_Static_assert(DRAW_RECORD_BYTES % 16 == 0, "a Draw record is whole vectors");
// make_keys takes x, y and z from the first three lanes of each record's first vector.
_Static_assert(DRAW_POSITION_OFFSET == 0, "a Draw record starts with its position");
_Static_assert(1 << RADIX_BITS == SORT_RADIX, "a digit is RADIX_BITS bits");
// Two passes, from order to spare and back, end in order.
_Static_assert(KEY_BITS == 2 * RADIX_BITS, "the passes end in sorter->order");

// The camera turns this far, radians, before the order is sorted again: about 0.1 degrees. Splats whose order a smaller
// turn swaps lie at nearly one depth, where either order looks the same.
static const float turn_threshold = 1.75e-3f;
// The largest key: 16 bits.
static const float key_max = (float)((1 << KEY_BITS) - 1);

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

static void mark_stuck(Sorter *sorter)
{
	__atomic_store_n(&sorter->stuck, true, __ATOMIC_RELEASE);
}

static void destroy_semaphore(sem_t *semaphore, const char *which)
{
	if (sem_destroy(semaphore) != 0)
		xsdk_log_write("splat: sem_destroy on the sort's %s failed: errno %d: 0x%08X", which, errno,
			(unsigned)STATUS_UNSUCCESSFUL);
}

// Where the workers' slice for worker index starts in a list of total: equal slices, in order.
static uint32_t slice_start(uint32_t total, uint32_t index)
{
	return (uint32_t)((uint64_t)total * index / SORT_WORKERS);
}

// The step the workers take together: each waits until all have reached it, and the last to reach it lets the others
// past. A semaphore that fails (logged) marks the sort stuck, and this worker goes on.
static void together(Sorter *sorter, SortWorker *worker)
{
	if (__atomic_add_fetch(&sorter->arrived, 1, __ATOMIC_ACQ_REL) < SORT_WORKERS) {
		if (!wait_semaphore(&worker->go, "step"))
			mark_stuck(sorter);
		return;
	}
	__atomic_store_n(&sorter->arrived, 0, __ATOMIC_RELEASE);
	for (uint32_t w = 0; w < SORT_WORKERS; w++) {
		if (w != worker->index && !post_semaphore(&sorter->workers[w].go, "step"))
			mark_stuck(sorter);
	}
}

// The visible Splats at places lo to hi of the job's list into list, the visible Chunks' Splats one after another in
// the file's order.
static void list_splats(const Sorter *sorter, uint32_t lo, uint32_t hi, uint32_t *list)
{
	if (lo >= hi)
		return;
	// The last visible Chunk starting at or before lo.
	uint32_t first = 0;
	uint32_t last = sorter->job_chunk_count - 1;
	while (first < last) {
		const uint32_t middle = (first + last + 1) / 2;
		if (sorter->job_starts[middle] <= lo)
			first = middle;
		else
			last = middle - 1;
	}
	uint32_t place = lo;
	for (uint32_t k = first; place < hi; k++) {
		const uint32_t chunk_first = sorter->job_chunks[k] * sorter->chunk_size;
		const uint32_t end = sorter->job_starts[k + 1] < hi ? sorter->job_starts[k + 1] : hi;
		for (; place < end; place++)
			list[place] = chunk_first + (place - sorter->job_starts[k]);
	}
}

// Splat splat's key, one at a time, by the fused sums make_keys's vectors use, so that one depth gives one key either
// way.
static uint32_t scalar_key(const Sorter *sorter, uint32_t splat, float key_scale, float key_offset)
{
	const float *const p = (const float *)(sorter->records + splat * DRAW_RECORD_WORDS + DRAW_POSITION_OFFSET / 4);
	const float *const forward = sorter->forward;
	const float depth = fmaf(forward[2], p[2], fmaf(forward[1], p[1], forward[0] * p[0]));
	return (uint32_t)fminf(fmaxf(fmaf(depth, key_scale, key_offset), 0.0f), key_max);
}

// The keys of the Splats at places lo to hi of list into the same places of keys, farthest first: 0 for the farthest
// depth along forward any visible Splat can have, 65535 for the nearest, so that sorting the keys up gives back to
// front. Equal depths give equal keys, which the radix sort keeps in the file's order, as the Reference renderer does.
//
// Four at a time in AltiVec, each group's positions turned from four records into x, y and z vectors, and the keys
// stored as vectors: a float made an integer on the scalar side goes through memory, and reading it back at once
// stalls the in-order core (a load-hit-store). The few at either end of the slice go one at a time, by the same fused
// sums, so that one depth gives one key whichever way it's reached.
static void make_keys(Sorter *sorter, const uint32_t *list, uint32_t *keys, uint32_t lo, uint32_t hi)
{
	const float range = sorter->farthest - sorter->nearest;
	const float scale = range > 0.0f ? key_max / range : 0.0f;
	// key = depth * key_scale + key_offset, before it's clamped to 0 to key_max.
#ifdef VIEWER_BREAK_SORT
	// Broken on purpose: front to back.
	const float key_scale = scale;
	const float key_offset = -sorter->nearest * scale;
#else
	const float key_scale = -scale;
	const float key_offset = sorter->farthest * scale;
#endif
	const float *const forward = sorter->forward;
	uint32_t i = lo;
	const uint32_t vector_end = hi & ~3u;
	for (; i < hi && (i & 3u); i++)
		keys[i] = scalar_key(sorter, list[i], key_scale, key_offset);
	const __vector float forward_x = { forward[0], forward[0], forward[0], forward[0] };
	const __vector float forward_y = { forward[1], forward[1], forward[1], forward[1] };
	const __vector float forward_z = { forward[2], forward[2], forward[2], forward[2] };
	const __vector float scales = { key_scale, key_scale, key_scale, key_scale };
	const __vector float offsets = { key_offset, key_offset, key_offset, key_offset };
	const __vector float zeros = { 0.0f, 0.0f, 0.0f, 0.0f };
	const __vector float maxima = { key_max, key_max, key_max, key_max };
	const __vector float *const records = (const __vector float *)sorter->records;
	for (; i < vector_end; i += 4) {
		// Each record's first vector: x, y, z, then the scale's first two halves.
		const __vector float r0 = vec_ld(0, records + list[i] * RECORD_VECTORS);
		const __vector float r1 = vec_ld(0, records + list[i + 1] * RECORD_VECTORS);
		const __vector float r2 = vec_ld(0, records + list[i + 2] * RECORD_VECTORS);
		const __vector float r3 = vec_ld(0, records + list[i + 3] * RECORD_VECTORS);
		const __vector float t0 = vec_mergeh(r0, r2);
		const __vector float t1 = vec_mergeh(r1, r3);
		const __vector float t2 = vec_mergel(r0, r2);
		const __vector float t3 = vec_mergel(r1, r3);
		const __vector float x = vec_mergeh(t0, t1);
		const __vector float y = vec_mergel(t0, t1);
		const __vector float z = vec_mergeh(t2, t3);
		const __vector float depth = vec_madd(forward_z, z, vec_madd(forward_y, y, vec_madd(forward_x, x, zeros)));
		const __vector float key = vec_min(vec_max(vec_madd(depth, scales, offsets), zeros), maxima);
		vec_st(vec_ctu(key, 0), 0, keys + i);
	}
	for (; i < hi; i++)
		keys[i] = scalar_key(sorter, list[i], key_scale, key_offset);
}

// The digit of key at shift.
static uint32_t digit_of(uint32_t key, uint32_t shift)
{
	return key >> shift & (SORT_RADIX - 1);
}

// This worker's count of each digit, at shift, among the keys at places lo to hi. A run of one digit is counted in a
// register and stored once: neighbouring Splats have near depths, so runs are common, and adding to the count just
// stored stalls the in-order core (a load-hit-store).
static void count_digits(SortWorker *worker, const uint32_t *keys, uint32_t lo, uint32_t hi, uint32_t shift)
{
	memset(worker->digits, 0, sizeof worker->digits);
	uint32_t i = lo;
	while (i < hi) {
		const uint32_t digit = digit_of(keys[i], shift);
		uint32_t run = 1;
		for (i++; i < hi && digit_of(keys[i], shift) == digit; i++)
			run++;
		worker->digits[digit] += run;
	}
}

// One stable pass of the radix sort for this worker's slice, lo to hi of from and its keys, once every worker has
// counted its digits: each Splat goes to its digit's place in to, after every smaller digit's Splats, and after its own
// digit's Splats from the slices before this one, which come earlier in the file's order. Its key goes with it to the
// same place of to_keys, unless that's NULL. A run of one digit keeps its place in a register, as count_digits does.
static void place_digits(const Sorter *sorter, const SortWorker *worker, const uint32_t *from,
	const uint32_t *from_keys, uint32_t *to, uint32_t *to_keys, uint32_t lo, uint32_t hi, uint32_t shift)
{
	uint32_t places[SORT_RADIX];
	uint32_t total = 0;
	for (uint32_t digit = 0; digit < SORT_RADIX; digit++) {
		uint32_t before = 0;
		uint32_t all = 0;
		for (uint32_t w = 0; w < SORT_WORKERS; w++) {
			const uint32_t n = sorter->workers[w].digits[digit];
#ifdef VIEWER_BREAK_WORKERS
			// Broken on purpose: the slices before this one not counted, so the workers' Splats land on each other's.
			(void)worker;
#else
			if (w < worker->index)
				before += n;
#endif
			all += n;
		}
		places[digit] = total + before;
		total += all;
	}
	uint32_t i = lo;
	while (i < hi) {
		const uint32_t digit = digit_of(from_keys[i], shift);
		uint32_t place = places[digit];
		do {
			to[place] = from[i];
			if (to_keys)
				to_keys[place] = from_keys[i];
			place++;
			i++;
		} while (i < hi && digit_of(from_keys[i], shift) == digit);
		places[digit] = place;
	}
}

// The records of the Splats at places lo to hi of the sorted order into the same places of the buffer being filled, a
// vector store at a time to 16-byte aligned GPU memory, which write-combined memory takes (xsdk docs/PITFALLS.md); then
// a barrier, so the stores have landed before done is posted. The order jumps about the records, so each is fetched
// into the cache PREFETCH_AHEAD records before it's copied.
static void copy_records(Sorter *sorter, uint32_t lo, uint32_t hi)
{
	const Quad *const in = (const Quad *)sorter->records;
	Quad *const out = (Quad *)(uintptr_t)sorter->buffers[sorter->filling];
	const uint32_t *const order = sorter->order;
	for (uint32_t i = lo; i < hi; i++) {
		if (i + PREFETCH_AHEAD < hi)
			__builtin_prefetch(in + order[i + PREFETCH_AHEAD] * RECORD_VECTORS);
		const Quad *const record = in + order[i] * RECORD_VECTORS;
		for (uint32_t v = 0; v < RECORD_VECTORS; v++)
			vec_st(vec_ld(0, record + v), 0, out + i * RECORD_VECTORS + v);
	}
	__sync_synchronize();
}

// Once the last worker has copied its slice: the job's times, and whether its buffer was drawn from while it ran.
static void finish_job(Sorter *sorter, uint32_t fence)
{
	uint64_t copied_us = sorter->sorted_us;
	perf_now_us(&copied_us);
	if (sorter->still_drawn || load_fence(sorter, sorter->filling) != fence)
		sorter->overlapped++;
	sorter->result = (SortTaken){ .taken = true,
		.sort_us = sorter->sorted_us - sorter->start_us,
		.copy_us = copied_us - sorter->sorted_us };
	if (!post_semaphore(&sorter->done, "done"))
		mark_stuck(sorter);
}

// A worker's share of a sort: its slice's keys, the radix sort's two passes with the others, then its slice's records.
static void sort_slice(Sorter *sorter, SortWorker *worker)
{
	const uint32_t lo = slice_start(sorter->job_splats, worker->index);
	const uint32_t hi = slice_start(sorter->job_splats, worker->index + 1);
	// The buffer's last draw must be done before the workers write it, and nothing may draw from it until they're done.
	// xsdk_gpu_fence_done only reads the word the GPU writes each fence's number to, which is why it's safe in the
	// graphics interrupt callback (xsdk gpu.h) and here, off the drawing thread; the workers make no other GPU call.
	const uint32_t fence = load_fence(sorter, sorter->filling);
	if (worker->index == 0) {
		sorter->still_drawn = fence && !xsdk_gpu_fence_done(fence);
		perf_now_us(&sorter->start_us);
	}
	list_splats(sorter, lo, hi, sorter->order);
	make_keys(sorter, sorter->order, sorter->keys, lo, hi);
	count_digits(worker, sorter->keys, lo, hi, 0);
	together(sorter, worker);
	place_digits(sorter, worker, sorter->order, sorter->keys, sorter->spare, sorter->spare_keys, lo, hi, 0);
	together(sorter, worker);
	count_digits(worker, sorter->spare_keys, lo, hi, RADIX_BITS);
	together(sorter, worker);
	// The last pass's keys aren't needed after it.
	place_digits(sorter, worker, sorter->spare, sorter->spare_keys, sorter->order, NULL, lo, hi, RADIX_BITS);
	together(sorter, worker);
	if (worker->index == 0) {
		sorter->sorted_us = sorter->start_us;
		perf_now_us(&sorter->sorted_us);
	}
	copy_records(sorter, lo, hi);
	if (__atomic_sub_fetch(&sorter->running, 1, __ATOMIC_ACQ_REL) == 0)
		finish_job(sorter, fence);
}

// A worker: its slice of each sort, until quit or a semaphore fails.
static uint32_t worker_main(void *context)
{
	SortWorker *const worker = context;
	Sorter *const sorter = worker->sorter;
	while (wait_semaphore(&worker->go, "request") && !sorter->quit)
		sort_slice(sorter, worker);
	return 0;
}

// Stops the workers started so far and closes their threads.
static void stop_workers(Sorter *sorter)
{
	sorter->quit = true;
	for (uint32_t w = 0; w < SORT_WORKERS; w++) {
		SortWorker *const worker = &sorter->workers[w];
		if (!worker->thread)
			continue;
		// A worker not told to quit, or not seen to end, may still run: the sort is stuck, and sorter_close keeps what it
		// may still use.
		if (post_semaphore(&worker->go, "request")) {
			const NTSTATUS status = NtWaitForSingleObjectEx(worker->thread, USER_MODE, 0, NULL);
			if (!NT_SUCCESS(status)) {
				xsdk_log_write("splat: NtWaitForSingleObjectEx on sort worker %u failed: 0x%08X", (unsigned)w,
					(unsigned)status);
				mark_stuck(sorter);
			}
		} else {
			mark_stuck(sorter);
		}
		const NTSTATUS status = NtClose(worker->thread);
		if (!NT_SUCCESS(status))
			xsdk_log_write("splat: NtClose of sort worker %u failed: 0x%08X", (unsigned)w, (unsigned)status);
		worker->thread = 0;
	}
}

NTSTATUS sorter_open(Sorter *sorter, const uint32_t *records, uint32_t count, const ChunkBox *boxes,
	uint32_t chunk_count, uint32_t chunk_size, volatile uint32_t *buffers[SORT_BUFFERS])
{
	memset(sorter, 0, sizeof *sorter);
	sorter->records = records;
	sorter->count = count;
	sorter->boxes = boxes;
	sorter->chunk_count = chunk_count;
	sorter->chunk_size = chunk_size;
	sorter->drawing = -1;
	for (uint32_t b = 0; b < SORT_BUFFERS; b++)
		sorter->buffers[b] = buffers[b];
	// At least one of each, so that an empty Scene's scratch isn't NULL. The lists start at 0, so that a list a broken
	// build leaves partly unwritten still names Splats there are.
	const size_t n = count ? count : 1;
	const size_t chunks = chunk_count ? chunk_count : 1;
	// The keys are stored a vector at a time: 16-byte aligned, a whole number of vectors.
	const size_t key_bytes = (n * sizeof *sorter->keys + 15) / 16 * 16;
	sorter->keys = aligned_alloc(16, key_bytes);
	sorter->spare_keys = aligned_alloc(16, key_bytes);
	sorter->order = calloc(n, sizeof *sorter->order);
	sorter->spare = calloc(n, sizeof *sorter->spare);
	sorter->visible = calloc(chunks, sizeof *sorter->visible);
	sorter->asked_visible = calloc(chunks, sizeof *sorter->asked_visible);
	sorter->job_chunks = calloc(chunks, sizeof *sorter->job_chunks);
	sorter->job_starts = calloc(chunks + 1, sizeof *sorter->job_starts);
	if (!sorter->keys || !sorter->spare_keys || !sorter->order || !sorter->spare || !sorter->visible ||
		!sorter->asked_visible || !sorter->job_chunks || !sorter->job_starts) {
		xsdk_log_write("splat: the sort's scratch for %u Splats in %u Chunks couldn't be had: 0x%08X",
			(unsigned)count, (unsigned)chunk_count, (unsigned)STATUS_NO_MEMORY);
		return STATUS_NO_MEMORY;
	}
	if (sem_init(&sorter->done, 0, 0) != 0) {
		xsdk_log_write("splat: sem_init for the sort failed: errno %d: 0x%08X", errno, (unsigned)STATUS_UNSUCCESSFUL);
		return STATUS_UNSUCCESSFUL;
	}
	sorter->done_made = true;
	for (uint32_t w = 0; w < SORT_WORKERS; w++) {
		SortWorker *const worker = &sorter->workers[w];
		worker->sorter = sorter;
		worker->index = w;
		if (sem_init(&worker->go, 0, 0) != 0) {
			xsdk_log_write("splat: sem_init for sort worker %u failed: errno %d: 0x%08X", (unsigned)w, errno,
				(unsigned)STATUS_UNSUCCESSFUL);
			stop_workers(sorter);
			return STATUS_UNSUCCESSFUL;
		}
		worker->go_made = true;
		const NTSTATUS status =
			xsdk_thread_create_on(&worker->thread, 0, worker_main, worker, SORT_FIRST_HARDWARE_THREAD + w);
		if (!NT_SUCCESS(status)) {
			xsdk_log_write("splat: xsdk_thread_create_on for sort worker %u failed: 0x%08X", (unsigned)w,
				(unsigned)status);
			worker->thread = 0;
			stop_workers(sorter);
			return status;
		}
	}
	sorter->started = true;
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
static bool took(Sorter *sorter, SortTaken *taken)
{
	sorter->busy = false;
	sorter->drawing = (int32_t)sorter->filling;
	sorter->sorts++;
	*taken = sorter->result;
	const uint32_t splats = sorter->buffer_splats[sorter->filling];
	if (splats)
		xsdk_gpu_invalidate(xsdk_gpu_address(sorter->buffers[sorter->filling]), splats * DRAW_RECORD_BYTES);
	return true;
}

// Takes in the sort under way once the last worker says it's done, waiting for that if wait. False if it isn't done, or
// the wait failed (logged), which marks the sort stuck.
static bool take_finished(Sorter *sorter, bool wait, SortTaken *taken)
{
	if (!wait)
		return sem_trywait(&sorter->done) == 0 && took(sorter, taken);
	if (!wait_semaphore(&sorter->done, "done")) {
		mark_stuck(sorter);
		return false;
	}
	return took(sorter, taken);
}


// The job for the Chunks visible this frame: their list, where each one's Splats start in the sorted list, the visible
// Splats, and the nearest and farthest depth along forward any of their boxes reaches.
static void set_job(Sorter *sorter, const float forward[3])
{
	uint32_t listed = 0;
	uint32_t splats = 0;
	float nearest = INFINITY;
	float farthest = -INFINITY;
	for (uint32_t c = 0; c < sorter->chunk_count; c++) {
		if (!sorter->visible[c])
			continue;
		const ChunkBox *const box = &sorter->boxes[c];
		float least = 0.0f;
		float most = 0.0f;
		for (uint32_t i = 0; i < 3; i++) {
			least += forward[i] * (forward[i] >= 0.0f ? box->min[i] : box->max[i]);
			most += forward[i] * (forward[i] >= 0.0f ? box->max[i] : box->min[i]);
		}
		nearest = fminf(nearest, least);
		farthest = fmaxf(farthest, most);
		const uint32_t first = c * sorter->chunk_size;
		const uint32_t left = sorter->count - first;
		const uint32_t in_chunk = left < sorter->chunk_size ? left : sorter->chunk_size;
		sorter->job_chunks[listed] = c;
		sorter->job_starts[listed] = splats;
		listed++;
		splats += in_chunk;
	}
	sorter->job_starts[listed] = splats;
	sorter->job_chunk_count = listed;
	sorter->job_splats = splats;
	sorter->nearest = listed ? nearest : 0.0f;
	sorter->farthest = listed ? farthest : 0.0f;
	memcpy(sorter->forward, forward, sizeof sorter->forward);
}

// Whether the Chunks this frame can see are those the last ask was for.
static bool same_visible(const Sorter *sorter)
{
	return memcmp(sorter->visible, sorter->asked_visible, sorter->chunk_count * sizeof *sorter->visible) == 0;
}

// Asks the workers to sort the visible Chunks along forward into the buffer not drawn from, once the GPU has finished
// its last draw from it: waiting for that if wait, else leaving the ask for a later frame. Counts an ask for the axis
// and Chunks the last ask was for, which a still camera would cause. Returns whether it asked.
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
	if (sorter->asked && memcmp(forward, sorter->asked_forward, sizeof sorter->asked_forward) == 0 &&
		same_visible(sorter))
		sorter->repeated++;
	set_job(sorter, forward);
	memcpy(sorter->asked_forward, forward, sizeof sorter->asked_forward);
	memcpy(sorter->asked_visible, sorter->visible, sorter->chunk_count * sizeof *sorter->visible);
	sorter->filling = filling;
	sorter->buffer_splats[filling] = sorter->job_splats;
	sorter->asked = true;
	sorter->running = SORT_WORKERS;
	// A worker not started would leave the others waiting on it at their first step.
	for (uint32_t w = 0; w < SORT_WORKERS; w++) {
		if (!post_semaphore(&sorter->workers[w].go, "request")) {
			mark_stuck(sorter);
			return false;
		}
	}
	sorter->busy = true;
	return true;
}

// Whether the camera's forward axis and the Chunks it sees call for a sort: none asked for yet, or other Chunks
// visible, or turned past the threshold since the last ask, or, with exact, any different from it.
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
	if (!same_visible(sorter))
		return true;
	if (exact)
		return memcmp(forward, sorter->asked_forward, sizeof sorter->asked_forward) != 0;
	return dot3(forward, sorter->asked_forward) < cosf(turn_threshold);
#endif
}

int32_t sorter_frame(Sorter *sorter, const Camera *camera, bool exact, uint32_t *splats, SortTaken *taken)
{
	*taken = (SortTaken){ 0 };
	*splats = 0;
	if (!sorter->started)
		return -1;
	if (sorter->busy)
		take_finished(sorter, false, taken);
	// Stuck, the last order done is drawn from here on.
	if (__atomic_load_n(&sorter->stuck, __ATOMIC_ACQUIRE)) {
		*splats = sorter->drawing < 0 ? 0 : sorter->buffer_splats[sorter->drawing];
		return sorter->drawing;
	}
	float forward[3];
	forward_of(camera, forward);
	sorter->chunks_visible = cull_chunks(sorter->boxes, sorter->chunk_count, camera, sorter->visible);
	if (!sorter->busy && wants_sort(sorter, forward, exact))
		ask_for_sort(sorter, forward, exact || sorter->drawing < 0);
	// Nothing to draw yet, or a check that needs this camera's order: wait for the sort under way. One that began before
	// this camera's ask was along another axis, so it's followed by one along this camera's.
	if (sorter->busy && (sorter->drawing < 0 || exact) && take_finished(sorter, true, taken) && exact &&
		wants_sort(sorter, forward, true) && ask_for_sort(sorter, forward, true))
		take_finished(sorter, true, taken);
	if (sorter->drawing < 0) {
		xsdk_log_write("splat: no sorted order to draw");
		return -1;
	}
	*splats = sorter->buffer_splats[sorter->drawing];
	return sorter->drawing;
}

void sorter_drawn(Sorter *sorter, uint32_t fence)
{
	if (sorter->drawing >= 0)
		__atomic_store_n(&sorter->fences[sorter->drawing], fence, __ATOMIC_RELEASE);
}

SortCounts sorter_close(Sorter *sorter)
{
	if (sorter->started && sorter->busy) {
		SortTaken ignored;
		take_finished(sorter, true, &ignored);
	}
	SortCounts counts = { .sorts = sorter->sorts, .overlapped = sorter->overlapped, .repeated = sorter->repeated };
	// Stopping the workers can find them stuck as well.
	if (!__atomic_load_n(&sorter->stuck, __ATOMIC_ACQUIRE))
		stop_workers(sorter);
	sorter->started = false;
	counts.stuck = __atomic_load_n(&sorter->stuck, __ATOMIC_ACQUIRE);
	if (counts.stuck) {
		xsdk_log_write("splat: a semaphore or thread of the sort's failed, so its workers, semaphores and scratch are "
					   "left as they are: 0x%08X",
			(unsigned)STATUS_UNSUCCESSFUL);
		return counts;
	}
	for (uint32_t w = 0; w < SORT_WORKERS; w++) {
		if (sorter->workers[w].go_made)
			destroy_semaphore(&sorter->workers[w].go, "worker's semaphore");
		sorter->workers[w].go_made = false;
	}
	if (sorter->done_made)
		destroy_semaphore(&sorter->done, "done");
	sorter->done_made = false;
	free(sorter->keys);
	free(sorter->spare_keys);
	free(sorter->order);
	free(sorter->spare);
	free(sorter->visible);
	free(sorter->asked_visible);
	free(sorter->job_chunks);
	free(sorter->job_starts);
	sorter->keys = NULL;
	sorter->spare_keys = NULL;
	sorter->order = NULL;
	sorter->spare = NULL;
	sorter->visible = NULL;
	sorter->asked_visible = NULL;
	sorter->job_chunks = NULL;
	sorter->job_starts = NULL;
	return counts;
}

void sort_counts_add(SortCounts *sorts, SortCounts more)
{
	sorts->sorts += more.sorts;
	sorts->overlapped += more.overlapped;
	sorts->repeated += more.repeated;
	sorts->stuck = sorts->stuck || more.stuck;
}
