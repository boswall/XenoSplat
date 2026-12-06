// Timing for free flight: a perf: line every PERF_PERIOD_S seconds with the Splat count, the frame time, the GPU time,
// and the sorts taken in, with their sort and copy times.
//
// The frame time runs from one xsdk_present_begin to the next, so at 60 fps it sits at 16.7 ms, and the vblanks missed
// say whether it held. The GPU time runs from the GPU's clock once it has gone idle before a frame's draws to its clock
// once it has gone idle after the frame's resolve: the frame's whole span on the GPU, label and resolve included, and
// any gap while it waited for the CPU's commands, not only the time it was busy.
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

// A period's count, total and largest of one measure.
typedef struct {
	uint32_t count;
	uint64_t total;
	uint64_t max;
} PerfTally;

typedef struct {
	uint32_t splat_count;
	// The GPU's clock copies, a start and an end a slot, and the fence after each slot's end.
	volatile uint32_t *clocks;
	uint32_t fences[PERF_SLOTS];
	bool pending[PERF_SLOTS];
	// This period's frames, from its first xsdk_present_begin, in microseconds.
	uint64_t period_start_us;
	uint64_t last_begin_us;
	// Frame times in microseconds; GPU times in the GPU's clock ticks, from the frames whose clocks came back.
	PerfTally frame_us;
	PerfTally gpu_ticks;
	// The sorts the drawing thread took in this period: their sort and copy times on the worker, in microseconds.
	PerfTally sort_us;
	PerfTally copy_us;
	uint32_t missed_at_start;
} Perf;

// Microseconds on the monotonic clock into us; false, logged the first time, if clock_gettime fails.
bool perf_now_us(uint64_t *us);

// Takes GPU memory for the clocks; the GPU open. Failures are logged with their status.
NTSTATUS perf_open(Perf *perf, uint32_t splat_count);
// After xsdk_present_begin, before the frame's draws: counts the frame, reads back a finished frame's GPU time, queues
// the GPU's clock, and logs a perf: line once a period has passed.
void perf_frame_start(Perf *perf, uint32_t frame);
// After the frame's resolve, before xsdk_present_end: queues the GPU's clock again, then a fence.
void perf_frame_end(Perf *perf, uint32_t frame);
// A sort the drawing thread took in this frame, with its times on the worker.
void perf_sorted(Perf *perf, uint64_t sort_us, uint64_t copy_us);
// Frees the clocks once the GPU is done with them.
void perf_close(Perf *perf);

#endif
