// Timing for free flight: a perf: line every PERF_PERIOD_S seconds with the Splat count, the frame time (from one
// xsdk_present_begin to the next) and the GPU time (the GPU's clock before a frame's draws and after its resolve).
#ifndef SPLAT_PERF_H
#define SPLAT_PERF_H

#include <stdbool.h>
#include <stdint.h>

#include "xsdk/kernel.h"

enum {
	PERF_PERIOD_S = 5,
	// Frames whose clocks may still be on their way: a frame's are read when its slot comes round again.
	PERF_SLOTS = 4,
};

typedef struct {
	uint32_t splat_count;
	// The GPU's clock copies, a start and an end a slot, and the fence after each slot's end.
	volatile uint32_t *clocks;
	uint32_t fences[PERF_SLOTS];
	bool pending[PERF_SLOTS];
	// This period's frames, from its first xsdk_present_begin, in microseconds.
	uint64_t period_start_us;
	uint64_t last_begin_us;
	uint32_t frames;
	uint64_t frame_total_us;
	uint64_t frame_max_us;
	uint32_t gpu_frames;
	uint64_t gpu_total_ticks;
	uint64_t gpu_max_ticks;
	uint32_t missed_at_start;
} Perf;

// Takes GPU memory for the clocks; the GPU open. Failures are logged with their status.
NTSTATUS perf_open(Perf *perf, uint32_t splat_count);
// After xsdk_present_begin, before the frame's draws: counts the frame, reads back a finished frame's GPU time, queues
// the GPU's clock, and logs a perf: line once a period has passed.
void perf_frame_start(Perf *perf, uint32_t frame);
// After the frame's resolve, before xsdk_present_end: queues the GPU's clock again, then a fence.
void perf_frame_end(Perf *perf, uint32_t frame);
// Frees the clocks once the GPU is done with them.
void perf_close(Perf *perf);

#endif
