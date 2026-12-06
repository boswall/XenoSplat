#include "perf.h"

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

static uint64_t now_us(void)
{
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	return (uint64_t)now.tv_sec * 1000000 + (uint64_t)now.tv_nsec / 1000;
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
	perf->frames = 0;
	perf->frame_total_us = 0;
	perf->frame_max_us = 0;
	perf->gpu_frames = 0;
	perf->gpu_total_ticks = 0;
	perf->gpu_max_ticks = 0;
	perf->missed_at_start = missed_vblanks();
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
	const uint64_t ticks = end - start;
	perf->gpu_frames++;
	perf->gpu_total_ticks += ticks;
	if (ticks > perf->gpu_max_ticks)
		perf->gpu_max_ticks = ticks;
}

static void log_period(const Perf *perf, uint64_t now)
{
	const double seconds = (double)(now - perf->period_start_us) / 1e6;
	const double frame_mean = perf->frames ? (double)perf->frame_total_us / perf->frames / 1000.0 : 0.0;
	const double gpu_mean = perf->gpu_frames ? (double)perf->gpu_total_ticks / perf->gpu_frames / gpu_ticks_per_ms : 0.0;
	xsdk_log_write("perf: %u Splats, %u frames in %.2f s, frame %.2f ms mean %.2f ms max, GPU %.2f ms mean %.2f ms max, "
				   "%u vblanks missed",
		(unsigned)perf->splat_count, (unsigned)perf->frames, seconds, frame_mean, (double)perf->frame_max_us / 1000.0,
		gpu_mean, (double)perf->gpu_max_ticks / gpu_ticks_per_ms, (unsigned)(missed_vblanks() - perf->missed_at_start));
}

void perf_frame_start(Perf *perf, uint32_t frame)
{
	const uint64_t now = now_us();
	if (frame == 0) {
		start_period(perf, now);
	} else {
		const uint64_t taken = now - perf->last_begin_us;
		perf->frames++;
		perf->frame_total_us += taken;
		if (taken > perf->frame_max_us)
			perf->frame_max_us = taken;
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
