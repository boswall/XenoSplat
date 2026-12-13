#include "checks.h"

#include <stdio.h>

#include "core.h"
#include "files.h"
#include "xsdk/gpu.h"
#include "xsdk/log.h"
#include "xsdk/present.h"
#include "xsdk/texture.h"

enum {
	FENCE_TIMEOUT_MS = 1000,
	FRAME_WIDTH = CORE_FRAME_WIDTH,
	FRAME_HEIGHT = CORE_FRAME_HEIGHT,
};

static uint32_t passed_count;
static uint32_t failed_count;

void check(const char *name, bool passed)
{
	xsdk_log_write("%s: %s", passed ? "PASS" : "FAIL", name);
	passed_count += passed;
	failed_count += !passed;
}

int finish(int status)
{
	xsdk_log_write("checks: %u passed, %u failed", (unsigned)passed_count, (unsigned)failed_count);
	return status != 0 || failed_count != 0;
}

// The frame the GPU has been asked to resolve to address, once it has, as a texture to download rows of. False, with
// the failed call logged, if it can't be read.
static bool open_frame(uint32_t address, XsdkTexture *frame)
{
	NTSTATUS status = xsdk_gpu_wait(xsdk_gpu_fence(), FENCE_TIMEOUT_MS);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: xsdk_gpu_wait failed: 0x%08X", (unsigned)status);
		return false;
	}
	// The frame lies in memory as a tiled texture does, so a download untiles it.
	status = xsdk_texture_init(frame, XSDK_FORMAT_A8R8G8B8, FRAME_WIDTH, FRAME_HEIGHT, 1, true);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: xsdk_texture_init failed: 0x%08X", (unsigned)status);
		return false;
	}
	xsdk_texture_attach(frame, xsdk_present_pixels(address));
	return true;
}

// A downloaded pixel as 0xRRGGBB: each holds its bytes B, G, R, then A (xsdk docs/HARDWARE.md, "A title's buffer on
// screen").
static uint32_t frame_rgb(uint32_t pixel)
{
	return __builtin_bswap32(pixel) & 0xFFFFFF;
}

// Row y of a frame open_frame opened, as downloaded pixels, in a buffer the next call overwrites.
static const uint32_t *frame_row(const XsdkTexture *frame, uint32_t y)
{
	static uint32_t row[FRAME_WIDTH];
	xsdk_texture_download_rows(frame, 0, y, 1, row, sizeof row);
	return row;
}

bool row_pixels(uint32_t address, uint32_t y, uint32_t argb, uint32_t *left_rgb, uint32_t *count)
{
	XsdkTexture frame;
	if (!open_frame(address, &frame))
		return false;
	const uint32_t *const row = frame_row(&frame, y);
	if (left_rgb)
		*left_rgb = frame_rgb(row[0]);
	*count = 0;
	for (uint32_t x = 0; x < FRAME_WIDTH; x++)
		*count += frame_rgb(row[x]) == (argb & 0xFFFFFF);
	return true;
}

bool check_text_row(uint32_t address, uint32_t y, uint32_t background_argb, uint32_t text_argb, const char *name)
{
	uint32_t background = 0;
	uint32_t text_pixels = 0;
	if (!row_pixels(address, y, text_argb, &background, &text_pixels))
		return false;
	const bool passed = background == (background_argb & 0xFFFFFF) && text_pixels > 0;
	if (!passed)
		xsdk_log_write("splat: row %u held %06X at its left edge, expected %06X, and %u pixels of text, %06X",
			(unsigned)y, (unsigned)background, (unsigned)(background_argb & 0xFFFFFF), (unsigned)text_pixels,
			(unsigned)(text_argb & 0xFFFFFF));
	check(name, passed);
	return true;
}

static bool within_tolerance(uint32_t actual, uint32_t expected, uint32_t tolerance)
{
	for (uint32_t shift = 0; shift <= 16; shift += 8) {
		const int difference = (int)(actual >> shift & 0xFF) - (int)(expected >> shift & 0xFF);
		if (difference > (int)tolerance || difference < -(int)tolerance)
			return false;
	}
	return true;
}

bool check_pixels(const ExpectedPixels *pixels, const char *scene_name, uint32_t address, const char *when)
{
	XsdkTexture frame;
	if (!open_frame(address, &frame))
		return false;
	for (uint32_t i = 0; i < pixels->pixel_count; i++) {
		const ExpectedPixel expected = pixels_at(pixels, i);
		const uint32_t actual = frame_rgb(frame_row(&frame, expected.y)[expected.x]);
		const bool passed = within_tolerance(actual, expected.rgb, pixels->tolerance);
		if (!passed)
			xsdk_log_write("splat: pixel (%u, %u) held %06X, expected %06X within %u", (unsigned)expected.x,
				(unsigned)expected.y, (unsigned)actual, (unsigned)expected.rgb, (unsigned)pixels->tolerance);
		char name[FILES_NAME_BYTES + 64];
		snprintf(name, sizeof name, "%s%s: pixel (%u, %u) is %06X", when, scene_name, (unsigned)expected.x,
			(unsigned)expected.y, (unsigned)expected.rgb);
		check(name, passed);
	}
	return true;
}

bool frame_hash(uint32_t address, uint32_t *hash)
{
	XsdkTexture frame;
	if (!open_frame(address, &frame))
		return false;
	uint32_t fnv = 2166136261u;
	for (uint32_t y = 0; y < FRAME_HEIGHT; y++) {
		const uint32_t *const row = frame_row(&frame, y);
		for (uint32_t x = 0; x < FRAME_WIDTH; x++)
			for (uint32_t shift = 0; shift < 32; shift += 8)
				fnv = (fnv ^ (row[x] >> shift & 0xFF)) * 16777619u;
	}
	*hash = fnv;
	return true;
}

bool text_hash(uint32_t address, uint32_t top, uint32_t height, uint32_t argb, uint32_t *hash, uint32_t *count)
{
	XsdkTexture frame;
	if (!open_frame(address, &frame))
		return false;
	uint32_t fnv = 2166136261u;
	*count = 0;
	for (uint32_t y = 0; y < height && top + y < FRAME_HEIGHT; y++) {
		const uint32_t *const row = frame_row(&frame, top + y);
		for (uint32_t x = 0; x < FRAME_WIDTH; x++) {
			if (frame_rgb(row[x]) != (argb & 0xFFFFFF))
				continue;
			const uint32_t place = y << 16 | x;
			for (uint32_t shift = 0; shift < 32; shift += 8)
				fnv = (fnv ^ (place >> shift & 0xFF)) * 16777619u;
			++*count;
		}
	}
	*hash = fnv;
	return true;
}

bool check_scaled_pixel(
	const ExpectedPixels *pixels, uint32_t index, float scale, uint32_t address, const char *name)
{
	XsdkTexture frame;
	if (!open_frame(address, &frame))
		return false;
	const ExpectedPixel expected = pixels_at(pixels, index);
	uint32_t scaled = 0;
	for (uint32_t shift = 0; shift <= 16; shift += 8)
		scaled |= (uint32_t)((float)(expected.rgb >> shift & 0xFF) * scale + 0.5f) << shift;
	const uint32_t actual = frame_rgb(frame_row(&frame, expected.y)[expected.x]);
	const bool passed = within_tolerance(actual, scaled, pixels->tolerance + 1);
	if (!passed)
		xsdk_log_write("splat: pixel (%u, %u) held %06X, expected %06X within %u", (unsigned)expected.x,
			(unsigned)expected.y, (unsigned)actual, (unsigned)scaled, (unsigned)pixels->tolerance + 1);
	check(name, passed);
	return true;
}
