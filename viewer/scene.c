#include "scene.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

// The file is big-endian, as the console is, so its numbers read as they lie.
_Static_assert(__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__, "Scene files are big-endian, as the console is");

enum {
	HEADER_BYTES = 80,
	CHUNK_BYTES = 48,
	SPLAT_BYTES = 16,
	VERSION = 1,
};

static uint32_t u32_at(const uint8_t *data, size_t offset)
{
	uint32_t value;
	memcpy(&value, data + offset, sizeof value);
	return value;
}

static float f32_at(const uint8_t *data, size_t offset)
{
	float value;
	memcpy(&value, data + offset, sizeof value);
	return value;
}

static uint32_t u16_at(const uint8_t *data, size_t offset)
{
	return (uint32_t)data[offset] << 8 | data[offset + 1];
}

static size_t splats_offset(uint32_t chunk_count)
{
	return HEADER_BYTES + (size_t)chunk_count * CHUNK_BYTES;
}

bool scene_parse(const uint8_t *data, uint32_t bytes, Scene *scene, char reason[SCENE_REASON_BYTES])
{
	memset(scene, 0, sizeof *scene);
	if (bytes < HEADER_BYTES) {
		snprintf(reason, SCENE_REASON_BYTES, "%u bytes, shorter than the %u-byte header", (unsigned)bytes,
			(unsigned)HEADER_BYTES);
		return false;
	}
	if (memcmp(data, "XSPL", 4) != 0) {
		snprintf(reason, SCENE_REASON_BYTES, "wrong magic %02X %02X %02X %02X", data[0], data[1], data[2], data[3]);
		return false;
	}
	const uint32_t version = u32_at(data, 4);
	if (version != VERSION) {
		snprintf(reason, SCENE_REASON_BYTES, "version %u, expected %u", (unsigned)version, (unsigned)VERSION);
		return false;
	}
	const uint32_t n = u32_at(data, 8);
	const uint32_t chunk_count = u32_at(data, 12);
	const uint32_t chunk_size = u32_at(data, 16);
	if (n == 0 || chunk_size == 0 || chunk_count != (uint32_t)(((uint64_t)n + chunk_size - 1) / chunk_size)) {
		snprintf(reason, SCENE_REASON_BYTES, "%u Splats in Chunks of %u can't make %u Chunks", (unsigned)n,
			(unsigned)chunk_size, (unsigned)chunk_count);
		return false;
	}
	if (n > SCENE_MAX_SPLATS) {
		snprintf(reason, SCENE_REASON_BYTES, "%u Splats, more than the %u the title takes", (unsigned)n,
			(unsigned)SCENE_MAX_SPLATS);
		return false;
	}
	const uint64_t expected = splats_offset(chunk_count) + (uint64_t)n * SPLAT_BYTES;
	if (bytes != expected) {
		snprintf(reason, SCENE_REASON_BYTES, "%u bytes, the header says %llu", (unsigned)bytes,
			(unsigned long long)expected);
		return false;
	}
	for (uint32_t c = 0; c < chunk_count; c++) {
		const size_t at = HEADER_BYTES + (size_t)c * CHUNK_BYTES;
		const uint32_t first = u32_at(data, at + 24);
		const uint32_t count = u32_at(data, at + 28);
		const uint32_t want_first = c * chunk_size;
		const uint32_t want_count = n - want_first < chunk_size ? n - want_first : chunk_size;
		if (first != want_first || count != want_count) {
			snprintf(reason, SCENE_REASON_BYTES, "Chunk %u holds Splats %u to %u, not %u to %u", (unsigned)c,
				(unsigned)first, (unsigned)(first + count), (unsigned)want_first, (unsigned)(want_first + want_count));
			return false;
		}
	}
	scene->splat_count = n;
	scene->chunk_count = chunk_count;
	scene->chunk_size = chunk_size;
	scene->data = data;
	for (int i = 0; i < 3; i++) {
		scene->start_position[i] = f32_at(data, 24 + 4 * (size_t)i);
		scene->start_target[i] = f32_at(data, 36 + 4 * (size_t)i);
		scene->background[i] = data[48 + i];
	}
	return true;
}

static uint32_t float_bits(float value)
{
	uint32_t bits;
	memcpy(&bits, &value, sizeof bits);
	return bits;
}

// The nearest half float, as xsdk's tests/test_vertex.c makes them; too small for a normal half is 0, and the
// Scene file's scales are far below a half's largest.
static uint32_t to_half(float value)
{
	const uint32_t bits = float_bits(value);
	const uint32_t sign = bits >> 16 & 0x8000;
	const int32_t exponent = (int32_t)(bits >> 23 & 0xFF) - 127 + 15;
	if (exponent <= 0)
		return sign;
	const uint32_t rounded = ((uint32_t)exponent << 10 | (bits & 0x7FFFFF) >> 13) + (bits >> 12 & 1);
	return (sign | rounded) & 0xFFFF;
}

// A component in -1 to 1 as SHORT4N stores it.
static uint32_t to_short_norm(float value)
{
	const float scaled = value * 32767.0f;
	const int32_t number = (int32_t)(scaled < 0.0f ? scaled - 0.5f : scaled + 0.5f);
	return (uint32_t)number & 0xFFFF;
}

// FORMAT.md, "Rotation": smallest-three in 24 bits, decoded to (w, x, y, z).
static void decode_rotation(const uint8_t *bytes, float q[4])
{
	const uint32_t word = (uint32_t)bytes[0] << 16 | (uint32_t)bytes[1] << 8 | bytes[2];
	const uint32_t largest = word >> 21 & 3;
	const float range = 0.70710678f;
	float sum = 0.0f;
	for (uint32_t slot = 0; slot < 3; slot++) {
		const uint32_t index = slot + (slot >= largest);
		const float value = ((float)(word >> (14 - 7 * slot) & 0x7F) - 64.0f) / 63.0f * range;
		q[index] = value;
		sum += value * value;
	}
	q[largest] = sqrtf(sum < 1.0f ? 1.0f - sum : 0.0f);
}

void scene_draw_record(const Scene *scene, uint32_t index, uint32_t words[DRAW_RECORD_WORDS])
{
	const uint8_t *const data = scene->data;
	const size_t chunk = HEADER_BYTES + (size_t)(index / scene->chunk_size) * CHUNK_BYTES;
	const uint8_t *const splat = data + splats_offset(scene->chunk_count) + (size_t)index * SPLAT_BYTES;
	// FORMAT.md, "Splat": position over the Chunk's box, scale log-encoded over its range.
	float position[3];
	float scale[3];
	const float log_min = f32_at(data, chunk + 32);
	const float log_max = f32_at(data, chunk + 36);
	for (int i = 0; i < 3; i++) {
		const float lo = f32_at(data, chunk + 4 * (size_t)i);
		const float hi = f32_at(data, chunk + 12 + 4 * (size_t)i);
		position[i] = lo + (float)u16_at(splat, 2 * (size_t)i) / 65535.0f * (hi - lo);
		scale[i] = expf(log_min + (float)splat[6 + i] / 255.0f * (log_max - log_min));
	}
	float q[4];
	decode_rotation(splat + 9, q);
	// In each 32-bit word, a format's first component lies in the low bits, the next above it (xsdk
	// tests/test_vertex.c, encode; docs/HARDWARE.md, "Vertex input, milestone 17").
	words[0] = float_bits(position[0]);
	words[1] = float_bits(position[1]);
	words[2] = float_bits(position[2]);
	words[3] = to_half(scale[0]) | to_half(scale[1]) << 16;
	words[4] = to_half(scale[2]);
	words[5] = to_short_norm(q[0]) | to_short_norm(q[1]) << 16;
	words[6] = to_short_norm(q[2]) | to_short_norm(q[3]) << 16;
	words[7] = (uint32_t)splat[12] | (uint32_t)splat[13] << 8 | (uint32_t)splat[14] << 16 | (uint32_t)splat[15] << 24;
}
