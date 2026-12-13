// The Check title's checks: what it can tell of itself from the log, as it can't see the screen. Each logs PASS: or
// FAIL: with its name; finish logs the tally.
#ifndef SPLAT_CHECKS_H
#define SPLAT_CHECKS_H

#include <stdbool.h>
#include <stdint.h>

#include "pixels.h"

void check(const char *name, bool passed);
// Logs the checks' tally and gives main's status: 1 if status isn't 0 or anything failed.
int finish(int status);

// Checks each expected pixel of the frame the GPU has been asked to resolve to address, each check named for the
// Scene file, led by when. Returns whether it could look.
bool check_pixels(const ExpectedPixels *pixels, const char *scene_name, uint32_t address, const char *when);
// Row y of the frame the GPU has been asked to resolve to address: its left end's colour as 0xRRGGBB into left_rgb,
// unless it's NULL, and how many of its pixels are argb's colour into count. False, with the failure logged, if it
// can't be read.
bool row_pixels(uint32_t address, uint32_t y, uint32_t argb, uint32_t *left_rgb, uint32_t *count);
// Checks that the frame the GPU has been asked to resolve to address holds background_argb at the left end of row y,
// and some pixels of text_argb along it, as text drawn across that row leaves: one check named name. Returns whether
// it could look.
bool check_text_row(uint32_t address, uint32_t y, uint32_t background_argb, uint32_t text_argb, const char *name);

// The FNV-1a hash of every pixel of the frame the GPU has been asked to resolve to address, into hash: two frames
// drawn alike hash alike. False, with the failure logged, if the frame can't be read.
bool frame_hash(uint32_t address, uint32_t *hash);
// The FNV-1a hash of where argb's colour lies in the rows from top, height of them, of the frame the GPU has been asked
// to resolve to address: each such pixel's x and its row within the band, into hash, and how many there are into
// count. Text drawn alike in that colour hashes alike over any background without it. False, with the failure
// logged, if the frame can't be read.
bool text_hash(uint32_t address, uint32_t top, uint32_t height, uint32_t argb, uint32_t *hash, uint32_t *count);
// Checks the expected pixel at index, each channel scaled by scale, against the frame resolved to address, within the
// file's tolerance and one more for rounding: one check named name. Returns whether it could look.
bool check_scaled_pixel(
	const ExpectedPixels *pixels, uint32_t index, float scale, uint32_t address, const char *name);

#endif
