// Timing for free flight: a perf: line every PERF_PERIOD_S seconds with the visible Splats, the frame time, the GPU
// time, and the sorts taken in, with their sort and copy times. The Viewer's Perf writes no lines. For a Benchmark
// (bench.h): no perf: lines, but every frame's and every sort's times kept, and one bench: line at the end with the
// min, median and p99 of each. The last PERF_PERIOD_S seconds' times are kept as well, for the Stats overlay
// (perf_figures).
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
	// The most frames, GPU times and sorts kept for the Stats overlay: PERF_PERIOD_S seconds of them at 60 a second,
	// and room to spare.
	PERF_WINDOW = 512,
};

// The latest PERF_WINDOW samples of a measure, oldest overwritten first, each with when it came and two values.
typedef struct {
	uint64_t at_us[PERF_WINDOW];
	uint32_t first[PERF_WINDOW];
	uint32_t second[PERF_WINDOW];
	uint32_t count;
	uint32_t next;
} PerfRing;

// A measure's median and 99th percentile over the window, in milliseconds.
typedef struct {
	double median_ms;
	double p99_ms;
} PerfSpread;

// The last PERF_PERIOD_S seconds, for the Stats overlay: frames a second; frame, GPU, sort and copy times; vblanks
// missed; sorts taken in a second. All 0 before the first frame.
typedef struct {
	double fps;
	PerfSpread frame;
	PerfSpread gpu;
	PerfSpread sort;
	PerfSpread copy;
	uint32_t missed;
	double sorts_per_second;
} PerfFigures;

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
	// The Splats each frame drew.
	PerfTally visible;
	uint32_t missed_at_start;
	// Whether perf: lines are logged: none until perf_log_lines.
	bool lines;
	// The Stats overlay's window: each frame's time and the vblanks missed by its start; each GPU time, in the GPU's
	// clock ticks; each sort's sort and copy times.
	PerfRing frames_kept;
	PerfRing gpus_kept;
	PerfRing sorts_kept;
	// A Benchmark's samples, while recording: frame times and sort and copy times in microseconds, GPU times in the
	// GPU's clock ticks, room for capacity of each. NULL in free flight.
	uint32_t *samples;
	uint32_t capacity;
	bool recording;
	uint32_t frames;
	uint32_t gpus;
	uint32_t sorts;
	// Samples with no room left: none should be.
	uint32_t dropped;
	uint64_t bench_start_us;
	// The Splats the Benchmark's frames drew.
	PerfTally bench_visible;
	uint32_t bench_missed_at_start;
} Perf;

// Microseconds on the monotonic clock into us; false, logged the first time, if clock_gettime fails.
bool perf_now_us(uint64_t *us);

// Takes GPU memory for the clocks; the GPU open. No perf: lines until perf_log_lines starts them. With bench_frames, a
// Benchmark's: never perf: lines, and room for that many frames' samples. Failures are logged with their status.
NTSTATUS perf_open(Perf *perf, uint32_t splat_count, uint32_t bench_frames);
// Starts or stops the perf: lines; started, a new period begins at the next frame.
void perf_log_lines(Perf *perf, bool lines);
// A new Scene, of splat_count Splats: the Stats overlay's window starts again.
void perf_scene(Perf *perf, uint32_t splat_count);
// The Stats overlay's figures, from the frames, GPU times and sorts of the last PERF_PERIOD_S seconds.
void perf_figures(const Perf *perf, PerfFigures *figures);
// After xsdk_present_begin, before the frame's draws: counts the frame, reads back a finished frame's GPU time, queues
// the GPU's clock, and logs a perf: line once a period has passed.
void perf_frame_start(Perf *perf, uint32_t frame);
// After the frame's resolve, before xsdk_present_end: queues the GPU's clock again, then a fence.
void perf_frame_end(Perf *perf, uint32_t frame);
// The Splats this frame draws, those in the visible Chunks.
void perf_drawn(Perf *perf, uint32_t splats);
// A sort the drawing thread took in this frame, with its times on the workers.
void perf_sorted(Perf *perf, uint64_t sort_us, uint64_t copy_us);
// Ends a Benchmark's recording after the frame just ended: waits for the frames' GPU times still on their way, then
// logs the bench: line. Nothing is recorded after it.
void perf_bench_end(Perf *perf);
// Frees the clocks once the GPU is done with them, and a Benchmark's samples.
void perf_close(Perf *perf);

#endif
