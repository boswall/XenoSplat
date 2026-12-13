#include "pixels.h"

#include <stdio.h>
#include <string.h>

#include "bytes.h"

// Where FORMAT.md puts each field: in the header, and in each pixel.
enum {
	VERSION = 1,
	HEADER_VERSION = 4,
	HEADER_WIDTH = 8,
	HEADER_HEIGHT = 12,
	HEADER_EYE = 16,
	HEADER_TARGET = 28,
	HEADER_FOV_Y = 40,
	HEADER_NEAR = 44,
	HEADER_FAR = 48,
	HEADER_TOLERANCE = 52,
	HEADER_PIXEL_COUNT = 56,
	PIXEL_X = 0,
	PIXEL_Y = 2,
	PIXEL_RGB = 4,
};

bool pixels_parse(const uint8_t *data, uint32_t bytes, ExpectedPixels *expected, char reason[PIXELS_REASON_BYTES])
{
	memset(expected, 0, sizeof *expected);
	if (bytes < PIXELS_HEADER_BYTES) {
		snprintf(reason, PIXELS_REASON_BYTES, "%u bytes, shorter than the %u-byte header", (unsigned)bytes,
			(unsigned)PIXELS_HEADER_BYTES);
		return false;
	}
	if (memcmp(data, "XPIX", 4) != 0) {
		snprintf(reason, PIXELS_REASON_BYTES, "wrong magic %02X %02X %02X %02X", data[0], data[1], data[2], data[3]);
		return false;
	}
	const uint32_t version = u32_at(data, HEADER_VERSION);
	if (version != VERSION) {
		snprintf(reason, PIXELS_REASON_BYTES, "version %u, expected %u", (unsigned)version, (unsigned)VERSION);
		return false;
	}
	const uint32_t count = u32_at(data, HEADER_PIXEL_COUNT);
	if ((uint64_t)bytes != PIXELS_HEADER_BYTES + (uint64_t)count * PIXELS_PIXEL_BYTES) {
		snprintf(reason, PIXELS_REASON_BYTES, "%u bytes, the header says %u pixels", (unsigned)bytes, (unsigned)count);
		return false;
	}
	Camera *const camera = &expected->camera;
	camera->width = u32_at(data, HEADER_WIDTH);
	camera->height = u32_at(data, HEADER_HEIGHT);
	for (uint32_t i = 0; i < 3; i++) {
		camera->eye[i] = f32_at(data, HEADER_EYE + 4 * i);
		camera->target[i] = f32_at(data, HEADER_TARGET + 4 * i);
	}
	camera->fov_y = f32_at(data, HEADER_FOV_Y);
	camera->near = f32_at(data, HEADER_NEAR);
	camera->far = f32_at(data, HEADER_FAR);
	expected->tolerance = u32_at(data, HEADER_TOLERANCE);
	expected->pixel_count = count;
	expected->data = data;
	return true;
}

ExpectedPixel pixels_at(const ExpectedPixels *expected, uint32_t index)
{
	const uint8_t *const pixel = expected->data + PIXELS_HEADER_BYTES + (size_t)index * PIXELS_PIXEL_BYTES;
	return (ExpectedPixel){
		.x = u16_at(pixel, PIXEL_X),
		.y = u16_at(pixel, PIXEL_Y),
		.rgb = (uint32_t)pixel[PIXEL_RGB] << 16 | (uint32_t)pixel[PIXEL_RGB + 1] << 8 | pixel[PIXEL_RGB + 2],
	};
}
