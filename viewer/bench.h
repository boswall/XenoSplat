// The Benchmark: with bench.txt beside the title, the camera flies a fixed orbit around the Start camera's target
// instead of following the pad, timing every frame, and logs one bench: line at the end (perf.h). bench.txt's first
// line gives the orbit's seconds; empty, it takes BENCH_DEFAULT_SECONDS.
//
// The orbit turns once about the vertical through the target, starting and ending at the Start camera, always looking
// at the target. Its distance eases from the Start camera's to half of it at the middle and back, so that it passes
// close in, where the Splats fill the screen.
#ifndef SPLAT_BENCH_H
#define SPLAT_BENCH_H

#include <stdbool.h>
#include <stdint.h>

#include "camera.h"
#include "xsdk/kernel.h"

enum {
	BENCH_DEFAULT_SECONDS = 30,
	BENCH_MAX_SECONDS = 600,
	BENCH_REASON_BYTES = 96,
};

// The share of the Start camera's distance the orbit comes in to, at its middle.
#define BENCH_CLOSEST_SHARE 0.5f

// Reads bench.txt's seconds from its text, bytes long: its first line, a whole number from 1 to BENCH_MAX_SECONDS, or
// empty for BENCH_DEFAULT_SECONDS. False, with why in reason, if it's anything else.
bool bench_parse(const uint8_t *text, uint32_t bytes, uint32_t *seconds, char reason[BENCH_REASON_BYTES]);

// The camera share of the way round the orbit from start, share from 0 to 1: start's planes and frame, its eye turned
// and drawn in about the target, looking at the target.
void bench_orbit(const Camera *start, float share, Camera *camera);

// The angle the eye turned about the vertical through target from one camera to the next, radians, signed.
float bench_turn(const Camera *from, const Camera *to);

#endif
