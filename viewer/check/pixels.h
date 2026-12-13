// Expected-pixels files (.pixels), version 1, as converter/FORMAT.md lays them out: the camera a check run draws from,
// the tolerance, and the pixels it checks.
#ifndef SPLAT_PIXELS_H
#define SPLAT_PIXELS_H

#include <stdbool.h>
#include <stdint.h>

#include "camera.h"

enum {
	PIXELS_HEADER_BYTES = 64,
	PIXELS_PIXEL_BYTES = 8,
	// The most pixels the title checks.
	PIXELS_MAX_PIXELS = 65536,
	PIXELS_MAX_BYTES = PIXELS_HEADER_BYTES + PIXELS_PIXEL_BYTES * PIXELS_MAX_PIXELS,
	PIXELS_REASON_BYTES = 160,
};

typedef struct {
	Camera camera;
	uint32_t tolerance;
	uint32_t pixel_count;
	// The file's bytes, which the pixels are read from and which this doesn't own.
	const uint8_t *data;
} ExpectedPixels;

typedef struct {
	uint32_t x;
	uint32_t y;
	// 0xRRGGBB.
	uint32_t rgb;
} ExpectedPixel;

// Checks the file's magic, version and length. False with the reason why for a file that doesn't match.
bool pixels_parse(const uint8_t *data, uint32_t bytes, ExpectedPixels *expected, char reason[PIXELS_REASON_BYTES]);

ExpectedPixel pixels_at(const ExpectedPixels *expected, uint32_t index);

#endif
