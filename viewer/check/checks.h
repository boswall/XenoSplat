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
// Checks that the frame the GPU has been asked to resolve to address holds background_argb at the left end of row y,
// and some pixels of text_argb along it, as text drawn across that row leaves: one check named name. Returns whether
// it could look.
bool check_text_row(uint32_t address, uint32_t y, uint32_t background_argb, uint32_t text_argb, const char *name);

#endif
