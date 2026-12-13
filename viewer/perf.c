#include "perf.h"

#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "xsdk/gpu.h"
#include "xsdk/log.h"
#include "xsdk/present.h"

enum {
	// A slot's two clock copies, each XSDK_GPU_CLOCK_WORDS words, 16 bytes apart.
	CLOCK_STRIDE_WORDS = 4,
	SLOT_WORDS = 2 * CLOCK_STRIDE_WORDS,
	CLOCKS_BYTES = PERF_SLOTS * SLOT_WORDS * 4,
	FENCE_TIMEOUT_MS = 1000,
	// A Benchmark's four measures, each with room for capacity samples, one after another.
	SAMPLE_FRAME = 0,
	SAMPLE_GPU = 1,
	SAMPLE_SORT = 2,
	SAMPLE_COPY = 3,
	SAMPLE_KINDS = 4,
};

// The GPU's clock, 498.75 ticks a microsecond (xsdk include/xsdk/gpu.h).
static const double gpu_ticks_per_ms = 498750.0;

bool perf_now_us(uint64_t *us)
{
	static bool logged;
	struct timespec now;
	if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) {
		if (!logged)
			xsdk_log_write("splat: clock_gettime failed: errno %d", errno);
		logged = true;
		return false;
	}
	*us = (uint64_t)now.tv_sec * 1000000 + (uint64_t)now.tv_nsec / 1000;
	return true;
}

static uint32_t missed_vblanks(void)
{
	XsdkPresentStats stats;
	xsdk_present_stats(&stats);
	return stats.missed;
}

static void start_period(Perf *perf, uint64_t now)
{
	perf->period_start_us = now;
	perf->frame_us = (PerfTally){ 0 };
	perf->gpu_ticks = (PerfTally){ 0 };
	perf->sort_us = (PerfTally){ 0 };
	perf->copy_us = (PerfTally){ 0 };
	perf->visible = (PerfTally){ 0 };
	perf->missed_at_start = missed_vblanks();
}

static uint32_t clamped(uint64_t value)
{
	return value > UINT32_MAX ? UINT32_MAX : (uint32_t)value;
}

static void keep(PerfRing *ring, uint64_t at_us, uint64_t first, uint64_t second)
{
	ring->at_us[ring->next] = at_us;
	ring->first[ring->next] = clamped(first);
	ring->second[ring->next] = clamped(second);
	ring->next = (ring->next + 1) % PERF_WINDOW;
	if (ring->count < PERF_WINDOW)
		ring->count++;
}

static void tally(PerfTally *tally, uint64_t value)
{
	tally->count++;
	tally->total += value;
	if (value > tally->max)
		tally->max = value;
}

static double mean(const PerfTally *tally)
{
	return tally->count ? (double)tally->total / tally->count : 0.0;
}

// Keeps one sample of a measure while a Benchmark records; *count is that measure's samples so far.
static void record(Perf *perf, uint32_t kind, uint32_t *count, uint64_t value)
{
	if (!perf->recording)
		return;
	if (*count >= perf->capacity) {
		perf->dropped++;
		return;
	}
	perf->samples[kind * perf->capacity + (*count)++] = clamped(value);
}

NTSTATUS perf_open(Perf *perf, uint32_t splat_count, uint32_t bench_frames)
{
	memset(perf, 0, sizeof *perf);
	perf->splat_count = splat_count;
	if (bench_frames) {
		const size_t bytes = (size_t)SAMPLE_KINDS * bench_frames * sizeof *perf->samples;
		perf->samples = malloc(bytes);
		if (!perf->samples) {
			xsdk_log_write("splat: malloc of %u bytes for the Benchmark's samples failed: 0x%08X", (unsigned)bytes,
				(unsigned)STATUS_NO_MEMORY);
			return STATUS_NO_MEMORY;
		}
		perf->capacity = bench_frames;
		perf->recording = true;
	}
	perf->clocks = xsdk_gpu_alloc(CLOCKS_BYTES);
	if (!perf->clocks) {
		xsdk_log_write("splat: xsdk_gpu_alloc of %u bytes for the clocks failed: 0x%08X", (unsigned)CLOCKS_BYTES,
			(unsigned)STATUS_NO_MEMORY);
		return STATUS_NO_MEMORY;
	}
	return STATUS_SUCCESS;
}

static uint32_t clock_address(const Perf *perf, uint32_t slot, uint32_t which)
{
	return xsdk_gpu_address(perf->clocks) + (slot * SLOT_WORDS + which * CLOCK_STRIDE_WORDS) * 4;
}

// The GPU time of the frame last in slot, once its fence has landed.
static void collect(Perf *perf, uint32_t slot)
{
	if (!perf->pending[slot])
		return;
	perf->pending[slot] = false;
	const NTSTATUS status = xsdk_gpu_wait(perf->fences[slot], FENCE_TIMEOUT_MS);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: xsdk_gpu_wait for a frame's clocks failed: 0x%08X", (unsigned)status);
		return;
	}
	volatile const uint32_t *const words = perf->clocks + slot * SLOT_WORDS;
	const uint64_t start = xsdk_gpu_clock_value(words);
	const uint64_t end = xsdk_gpu_clock_value(words + CLOCK_STRIDE_WORDS);
	tally(&perf->gpu_ticks, end - start);
	keep(&perf->gpus_kept, perf->last_begin_us, end - start, 0);
	record(perf, SAMPLE_GPU, &perf->gpus, end - start);
}

static void log_period(const Perf *perf, uint64_t now)
{
	const double seconds = (double)(now - perf->period_start_us) / 1e6;
	// The GPU's frames are those whose clocks came back this period, a few frames behind, fewer if a fence wait failed.
	xsdk_log_write("perf: %.0f of %u Splats visible, %u frames in %.2f s, frame %.2f ms mean %.2f ms max, GPU %.2f ms "
				   "mean %.2f ms max over %u frames, %u vblanks missed, %u sorts, sort %.2f ms mean %.2f ms max, copy "
				   "%.2f ms mean %.2f ms max",
		mean(&perf->visible), (unsigned)perf->splat_count, (unsigned)perf->frame_us.count, seconds,
		mean(&perf->frame_us) / 1000.0, (double)perf->frame_us.max / 1000.0, mean(&perf->gpu_ticks) / gpu_ticks_per_ms,
		(double)perf->gpu_ticks.max / gpu_ticks_per_ms, (unsigned)perf->gpu_ticks.count,
		(unsigned)(missed_vblanks() - perf->missed_at_start), (unsigned)perf->sort_us.count,
		mean(&perf->sort_us) / 1000.0, (double)perf->sort_us.max / 1000.0, mean(&perf->copy_us) / 1000.0,
		(double)perf->copy_us.max / 1000.0);
}

void perf_drawn(Perf *perf, uint32_t splats)
{
	tally(&perf->visible, splats);
	if (perf->recording)
		tally(&perf->bench_visible, splats);
}

void perf_sorted(Perf *perf, uint64_t sort_us, uint64_t copy_us)
{
	tally(&perf->sort_us, sort_us);
	tally(&perf->copy_us, copy_us);
	keep(&perf->sorts_kept, perf->last_begin_us, sort_us, copy_us);
	uint32_t copies = perf->sorts;
	record(perf, SAMPLE_SORT, &perf->sorts, sort_us);
	record(perf, SAMPLE_COPY, &copies, copy_us);
}

void perf_frame_start(Perf *perf, uint32_t frame)
{
	uint64_t now;
	if (!perf_now_us(&now))
		now = perf->last_begin_us;
	if (frame == 0) {
		start_period(perf, now);
		perf->bench_start_us = now;
		perf->bench_missed_at_start = perf->missed_at_start;
	} else {
		tally(&perf->frame_us, now - perf->last_begin_us);
		keep(&perf->frames_kept, now, now - perf->last_begin_us, missed_vblanks());
		record(perf, SAMPLE_FRAME, &perf->frames, now - perf->last_begin_us);
	}
	perf->last_begin_us = now;
	const uint32_t slot = frame % PERF_SLOTS;
	collect(perf, slot);
	if (perf->lines && !perf->samples && now - perf->period_start_us >= (uint64_t)PERF_PERIOD_S * 1000000) {
		log_period(perf, now);
		start_period(perf, now);
	}
	xsdk_gpu_write_clock(clock_address(perf, slot, 0), true);
}

void perf_frame_end(Perf *perf, uint32_t frame)
{
	const uint32_t slot = frame % PERF_SLOTS;
	xsdk_gpu_write_clock(clock_address(perf, slot, 1), true);
	perf->fences[slot] = xsdk_gpu_fence();
	perf->pending[slot] = true;
}

static int compare_samples(const void *a, const void *b)
{
	const uint32_t x = *(const uint32_t *)a;
	const uint32_t y = *(const uint32_t *)b;
	return (x > y) - (x < y);
}

// A measure's min, median and p99 by nearest rank (the smallest sample at or above that share of them), each divided
// by per_ms; all 0 for no samples. Sorts the samples.
static void spread(uint32_t *samples, uint32_t count, double per_ms, double out[3])
{
	if (count == 0) {
		out[0] = out[1] = out[2] = 0.0;
		return;
	}
	qsort(samples, count, sizeof *samples, compare_samples);
	const uint32_t median = (count + 1) / 2 - 1;
	const uint32_t p99 = (uint32_t)ceil(0.99 * count) - 1;
	out[0] = samples[0] / per_ms;
	out[1] = samples[median] / per_ms;
	out[2] = samples[p99] / per_ms;
}

void perf_log_lines(Perf *perf, bool lines)
{
	if (lines && !perf->lines)
		start_period(perf, perf->last_begin_us);
	perf->lines = lines;
}

void perf_scene(Perf *perf, uint32_t splat_count)
{
	perf->splat_count = splat_count;
	// Emptied from the first slot, which is where kept_since reads from while a ring isn't full.
	perf->frames_kept.count = perf->frames_kept.next = 0;
	perf->gpus_kept.count = perf->gpus_kept.next = 0;
	perf->sorts_kept.count = perf->sorts_kept.next = 0;
}

// The first or second values of ring's samples that came within the window, from since_us on, into samples; gives how
// many.
static uint32_t kept_since(const PerfRing *ring, bool first, uint64_t since_us, uint32_t samples[PERF_WINDOW])
{
	uint32_t count = 0;
	for (uint32_t i = 0; i < ring->count; i++)
		if (ring->at_us[i] >= since_us)
			samples[count++] = first ? ring->first[i] : ring->second[i];
	return count;
}

static PerfSpread kept_spread(const PerfRing *ring, bool first, uint64_t since_us, double per_ms)
{
	static uint32_t samples[PERF_WINDOW];
	double out[3];
	spread(samples, kept_since(ring, first, since_us, samples), per_ms, out);
	return (PerfSpread){ .median_ms = out[1], .p99_ms = out[2] };
}

void perf_figures(const Perf *perf, PerfFigures *figures)
{
	*figures = (PerfFigures){ 0 };
	const PerfRing *const frames = &perf->frames_kept;
	if (frames->count == 0)
		return;
	const uint64_t now = perf->last_begin_us;
	const uint64_t since = now > (uint64_t)PERF_PERIOD_S * 1000000 ? now - (uint64_t)PERF_PERIOD_S * 1000000 : 0;
	// The window's frames, how long they took together, and the vblanks missed since the first began.
	uint64_t span_us = 0;
	uint32_t count = 0;
	uint32_t missed_first = 0;
	uint64_t first_at = UINT64_MAX;
	for (uint32_t i = 0; i < frames->count; i++) {
		if (frames->at_us[i] < since)
			continue;
		count++;
		span_us += frames->first[i];
		if (frames->at_us[i] < first_at) {
			first_at = frames->at_us[i];
			missed_first = frames->second[i];
		}
	}
	if (count == 0 || span_us == 0)
		return;
	const double seconds = (double)span_us / 1e6;
	figures->fps = count / seconds;
	figures->frame = kept_spread(frames, true, since, 1000.0);
	figures->gpu = kept_spread(&perf->gpus_kept, true, since, gpu_ticks_per_ms);
	figures->sort = kept_spread(&perf->sorts_kept, true, since, 1000.0);
	figures->copy = kept_spread(&perf->sorts_kept, false, since, 1000.0);
	figures->missed = missed_vblanks() - missed_first;
	uint32_t sorts = 0;
	for (uint32_t i = 0; i < perf->sorts_kept.count; i++)
		sorts += perf->sorts_kept.at_us[i] >= since;
	figures->sorts_per_second = sorts / seconds;
}

void perf_bench_end(Perf *perf)
{
	if (!perf->recording)
		return;
	for (uint32_t slot = 0; slot < PERF_SLOTS; slot++)
		collect(perf, slot);
	perf->recording = false;
	uint64_t now;
	if (!perf_now_us(&now))
		now = perf->last_begin_us;
	if (perf->dropped)
		xsdk_log_write("splat: %u of the Benchmark's samples had no room", (unsigned)perf->dropped);
	double frame[3];
	double gpu[3];
	double sort[3];
	double copy[3];
	const uint32_t capacity = perf->capacity;
	spread(perf->samples + SAMPLE_FRAME * capacity, perf->frames, 1000.0, frame);
	spread(perf->samples + SAMPLE_GPU * capacity, perf->gpus, gpu_ticks_per_ms, gpu);
	spread(perf->samples + SAMPLE_SORT * capacity, perf->sorts, 1000.0, sort);
	spread(perf->samples + SAMPLE_COPY * capacity, perf->sorts, 1000.0, copy);
	xsdk_log_write("bench: %.0f of %u Splats visible, %.2f s, %u frames, %u vblanks missed; min/median/p99: frame "
				   "%.2f/%.2f/%.2f ms, GPU %.2f/%.2f/%.2f ms over %u frames, sort %.2f/%.2f/%.2f ms, copy %.2f/%.2f/%.2f "
				   "ms over %u sorts",
		mean(&perf->bench_visible), (unsigned)perf->splat_count, (double)(now - perf->bench_start_us) / 1e6,
		(unsigned)perf->frames, (unsigned)(missed_vblanks() - perf->bench_missed_at_start), frame[0], frame[1],
		frame[2], gpu[0], gpu[1], gpu[2], (unsigned)perf->gpus, sort[0], sort[1], sort[2], copy[0], copy[1], copy[2],
		(unsigned)perf->sorts);
}

void perf_close(Perf *perf)
{
	free(perf->samples);
	perf->samples = NULL;
	if (!perf->clocks)
		return;
	const NTSTATUS status = xsdk_gpu_wait(xsdk_gpu_fence(), FENCE_TIMEOUT_MS);
	if (!NT_SUCCESS(status))
		xsdk_log_write("splat: xsdk_gpu_wait before freeing the clocks failed: 0x%08X", (unsigned)status);
	xsdk_gpu_free(perf->clocks);
	perf->clocks = NULL;
}
