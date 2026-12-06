#include "perf.h"

#include <errno.h>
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
	perf->missed_at_start = missed_vblanks();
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

NTSTATUS perf_open(Perf *perf, uint32_t splat_count)
{
	memset(perf, 0, sizeof *perf);
	perf->splat_count = splat_count;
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
}

static void log_period(const Perf *perf, uint64_t now)
{
	const double seconds = (double)(now - perf->period_start_us) / 1e6;
	// The GPU's frames are those whose clocks came back this period, a few frames behind, fewer if a fence wait failed.
	xsdk_log_write("perf: %u Splats, %u frames in %.2f s, frame %.2f ms mean %.2f ms max, GPU %.2f ms mean %.2f ms max "
				   "over %u frames, %u vblanks missed, %u sorts, sort %.2f ms mean %.2f ms max, copy %.2f ms mean %.2f ms "
				   "max",
		(unsigned)perf->splat_count, (unsigned)perf->frame_us.count, seconds, mean(&perf->frame_us) / 1000.0,
		(double)perf->frame_us.max / 1000.0, mean(&perf->gpu_ticks) / gpu_ticks_per_ms,
		(double)perf->gpu_ticks.max / gpu_ticks_per_ms, (unsigned)perf->gpu_ticks.count,
		(unsigned)(missed_vblanks() - perf->missed_at_start), (unsigned)perf->sort_us.count,
		mean(&perf->sort_us) / 1000.0, (double)perf->sort_us.max / 1000.0, mean(&perf->copy_us) / 1000.0,
		(double)perf->copy_us.max / 1000.0);
}

void perf_sorted(Perf *perf, uint64_t sort_us, uint64_t copy_us)
{
	tally(&perf->sort_us, sort_us);
	tally(&perf->copy_us, copy_us);
}

void perf_frame_start(Perf *perf, uint32_t frame)
{
	uint64_t now;
	if (!perf_now_us(&now))
		now = perf->last_begin_us;
	if (frame == 0) {
		start_period(perf, now);
	} else {
		tally(&perf->frame_us, now - perf->last_begin_us);
	}
	perf->last_begin_us = now;
	const uint32_t slot = frame % PERF_SLOTS;
	collect(perf, slot);
	if (now - perf->period_start_us >= (uint64_t)PERF_PERIOD_S * 1000000) {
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

void perf_close(Perf *perf)
{
	if (!perf->clocks)
		return;
	const NTSTATUS status = xsdk_gpu_wait(xsdk_gpu_fence(), FENCE_TIMEOUT_MS);
	if (!NT_SUCCESS(status))
		xsdk_log_write("splat: xsdk_gpu_wait before freeing the clocks failed: 0x%08X", (unsigned)status);
	xsdk_gpu_free(perf->clocks);
	perf->clocks = NULL;
}
