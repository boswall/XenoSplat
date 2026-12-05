#include "pixels.h"

#include <stdio.h>
#include <string.h>

_Static_assert(__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__, "expected-pixels files are big-endian, as the console is");

enum {
	HEADER_BYTES = 64,
	PIXEL_BYTES = 8,
	VERSION = 1,
};

static uint32_t u32_at(const uint8_t *data, uint32_t offset)
{
	uint32_t value;
	memcpy(&value, data + offset, sizeof value);
	return value;
}

static float f32_at(const uint8_t *data, uint32_t offset)
{
	float value;
	memcpy(&value, data + offset, sizeof value);
	return value;
}

bool pixels_parse(const uint8_t *data, uint32_t bytes, ExpectedPixels *expected, char reason[PIXELS_REASON_BYTES])
{
	memset(expected, 0, sizeof *expected);
	if (bytes < HEADER_BYTES) {
		snprintf(reason, PIXELS_REASON_BYTES, "%u bytes, shorter than the %u-byte header", (unsigned)bytes,
			(unsigned)HEADER_BYTES);
		return false;
	}
	if (memcmp(data, "XPIX", 4) != 0) {
		snprintf(reason, PIXELS_REASON_BYTES, "wrong magic %02X %02X %02X %02X", data[0], data[1], data[2], data[3]);
		return false;
	}
	const uint32_t version = u32_at(data, 4);
	if (version != VERSION) {
		snprintf(reason, PIXELS_REASON_BYTES, "version %u, expected %u", (unsigned)version, (unsigned)VERSION);
		return false;
	}
	const uint32_t count = u32_at(data, 56);
	if ((uint64_t)bytes != HEADER_BYTES + (uint64_t)count * PIXEL_BYTES) {
		snprintf(reason, PIXELS_REASON_BYTES, "%u bytes, the header says %u pixels", (unsigned)bytes, (unsigned)count);
		return false;
	}
	expected->width = u32_at(data, 8);
	expected->height = u32_at(data, 12);
	for (uint32_t i = 0; i < 3; i++) {
		expected->eye[i] = f32_at(data, 16 + 4 * i);
		expected->target[i] = f32_at(data, 28 + 4 * i);
	}
	expected->fov_y = f32_at(data, 40);
	expected->near = f32_at(data, 44);
	expected->far = f32_at(data, 48);
	expected->tolerance = u32_at(data, 52);
	expected->pixel_count = count;
	expected->data = data;
	return true;
}

ExpectedPixel pixels_at(const ExpectedPixels *expected, uint32_t index)
{
	const uint8_t *const pixel = expected->data + HEADER_BYTES + index * PIXEL_BYTES;
	return (ExpectedPixel){
		.x = (uint32_t)pixel[0] << 8 | pixel[1],
		.y = (uint32_t)pixel[2] << 8 | pixel[3],
		.rgb = (uint32_t)pixel[4] << 16 | (uint32_t)pixel[5] << 8 | pixel[6],
	};
}
