#include "scene.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "bytes.h"

// Where FORMAT.md puts each field: in the header, in each Chunk, and in each Splat.
enum {
	VERSION = 1,
	HEADER_VERSION = 4,
	HEADER_SPLAT_COUNT = 8,
	HEADER_CHUNK_COUNT = 12,
	HEADER_CHUNK_SIZE = 16,
	HEADER_START_POSITION = 24,
	HEADER_START_TARGET = 36,
	HEADER_BACKGROUND = 48,
	HEADER_BOUNDS_MIN = 52,
	HEADER_BOUNDS_MAX = 64,
	CHUNK_BOX_MIN = 0,
	CHUNK_BOX_MAX = 12,
	CHUNK_FIRST_SPLAT = 24,
	CHUNK_SPLAT_COUNT = 28,
	CHUNK_LOG_SCALE_MIN = 32,
	CHUNK_LOG_SCALE_MAX = 36,
	SPLAT_POSITION = 0,
	SPLAT_SCALE = 6,
	SPLAT_ROTATION = 9,
	SPLAT_COLOUR = 12,
};

static size_t splats_offset(uint32_t chunk_count)
{
	return SCENE_HEADER_BYTES + (size_t)chunk_count * SCENE_CHUNK_BYTES;
}

bool scene_parse(const uint8_t *data, uint32_t bytes, Scene *scene, char reason[SCENE_REASON_BYTES])
{
	memset(scene, 0, sizeof *scene);
	if (bytes < SCENE_HEADER_BYTES) {
		snprintf(reason, SCENE_REASON_BYTES, "%u bytes, shorter than the %u-byte header", (unsigned)bytes,
			(unsigned)SCENE_HEADER_BYTES);
		return false;
	}
	if (memcmp(data, "XSPL", 4) != 0) {
		snprintf(reason, SCENE_REASON_BYTES, "wrong magic %02X %02X %02X %02X", data[0], data[1], data[2], data[3]);
		return false;
	}
	const uint32_t version = u32_at(data, HEADER_VERSION);
	if (version != VERSION) {
		snprintf(reason, SCENE_REASON_BYTES, "version %u, expected %u", (unsigned)version, (unsigned)VERSION);
		return false;
	}
	const uint32_t splat_count = u32_at(data, HEADER_SPLAT_COUNT);
	const uint32_t chunk_count = u32_at(data, HEADER_CHUNK_COUNT);
	const uint32_t chunk_size = u32_at(data, HEADER_CHUNK_SIZE);
	const uint64_t chunks_needed = chunk_size ? ((uint64_t)splat_count + chunk_size - 1) / chunk_size : 0;
	if (splat_count == 0 || chunk_size == 0 || chunk_count != chunks_needed) {
		snprintf(reason, SCENE_REASON_BYTES, "%u Splats in Chunks of %u can't make %u Chunks", (unsigned)splat_count,
			(unsigned)chunk_size, (unsigned)chunk_count);
		return false;
	}
	if (splat_count > SCENE_MAX_SPLATS) {
		snprintf(reason, SCENE_REASON_BYTES, "%u Splats, more than the %u the title takes", (unsigned)splat_count,
			(unsigned)SCENE_MAX_SPLATS);
		return false;
	}
	const uint64_t expected = splats_offset(chunk_count) + (uint64_t)splat_count * SCENE_SPLAT_BYTES;
	if (bytes != expected) {
		snprintf(reason, SCENE_REASON_BYTES, "%u bytes, the header says %llu", (unsigned)bytes,
			(unsigned long long)expected);
		return false;
	}
	for (uint32_t c = 0; c < chunk_count; c++) {
		const size_t at = SCENE_HEADER_BYTES + (size_t)c * SCENE_CHUNK_BYTES;
		const uint32_t first = u32_at(data, at + CHUNK_FIRST_SPLAT);
		const uint32_t count = u32_at(data, at + CHUNK_SPLAT_COUNT);
		const uint32_t want_first = c * chunk_size;
		const uint32_t want_count = splat_count - want_first < chunk_size ? splat_count - want_first : chunk_size;
		if (first != want_first || count != want_count) {
			snprintf(reason, SCENE_REASON_BYTES, "Chunk %u holds Splats %u to %u, not %u to %u", (unsigned)c,
				(unsigned)first, (unsigned)(first + count), (unsigned)want_first, (unsigned)(want_first + want_count));
			return false;
		}
	}
	scene->splat_count = splat_count;
	scene->chunk_count = chunk_count;
	scene->chunk_size = chunk_size;
	scene->data = data;
	for (int i = 0; i < 3; i++) {
		scene->start_position[i] = f32_at(data, HEADER_START_POSITION + 4 * (size_t)i);
		scene->start_target[i] = f32_at(data, HEADER_START_TARGET + 4 * (size_t)i);
		scene->background[i] = data[HEADER_BACKGROUND + i];
		scene->bounds_min[i] = f32_at(data, HEADER_BOUNDS_MIN + 4 * (size_t)i);
		scene->bounds_max[i] = f32_at(data, HEADER_BOUNDS_MAX + 4 * (size_t)i);
	}
	return true;
}

float scene_reach(const Scene *scene)
{
	float diagonal = 0.0f;
	float distance = 0.0f;
	for (int i = 0; i < 3; i++) {
		const float extent = scene->bounds_max[i] - scene->bounds_min[i];
		const float away = scene->start_position[i] - 0.5f * (scene->bounds_min[i] + scene->bounds_max[i]);
		diagonal += extent * extent;
		distance += away * away;
	}
	const float reach = sqrtf(diagonal) + sqrtf(distance);
	return reach > 1e-3f ? reach : 1e-3f;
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

void scene_chunk_box(const Scene *scene, uint32_t chunk, float box_min[3], float box_max[3])
{
	const size_t at = SCENE_HEADER_BYTES + (size_t)chunk * SCENE_CHUNK_BYTES;
	for (int i = 0; i < 3; i++) {
		box_min[i] = f32_at(scene->data, at + CHUNK_BOX_MIN + 4 * (size_t)i);
		box_max[i] = f32_at(scene->data, at + CHUNK_BOX_MAX + 4 * (size_t)i);
	}
}

void scene_draw_record(const Scene *scene, uint32_t index, uint32_t words[DRAW_RECORD_WORDS])
{
	const uint8_t *const data = scene->data;
	const size_t chunk = SCENE_HEADER_BYTES + (size_t)(index / scene->chunk_size) * SCENE_CHUNK_BYTES;
	const uint8_t *const splat = data + splats_offset(scene->chunk_count) + (size_t)index * SCENE_SPLAT_BYTES;
	// FORMAT.md, "Splat": position over the Chunk's box, scale log-encoded over its range.
	float position[3];
	float scale[3];
	const float log_min = f32_at(data, chunk + CHUNK_LOG_SCALE_MIN);
	const float log_max = f32_at(data, chunk + CHUNK_LOG_SCALE_MAX);
	for (int i = 0; i < 3; i++) {
		const float lo = f32_at(data, chunk + CHUNK_BOX_MIN + 4 * (size_t)i);
		const float hi = f32_at(data, chunk + CHUNK_BOX_MAX + 4 * (size_t)i);
		position[i] = lo + (float)u16_at(splat, SPLAT_POSITION + 2 * (size_t)i) / 65535.0f * (hi - lo);
		scale[i] = expf(log_min + (float)splat[SPLAT_SCALE + i] / 255.0f * (log_max - log_min));
	}
	float q[4];
	decode_rotation(splat + SPLAT_ROTATION, q);
#ifdef VIEWER_BREAK_QUATERNION
	// Broken on purpose: w and x swapped, so every turned Splat lies along the wrong axis.
	const float w = q[0];
	q[0] = q[1];
	q[1] = w;
#endif
	// In each 32-bit word, a format's first component lies in the low bits, the next above it (xsdk
	// tests/test_vertex.c, encode; docs/HARDWARE.md, "Vertex input, milestone 17").
	words[0] = float_bits(position[0]);
	words[1] = float_bits(position[1]);
	words[2] = float_bits(position[2]);
	words[3] = to_half(scale[0]) | to_half(scale[1]) << 16;
	words[4] = to_half(scale[2]);
	words[5] = to_short_norm(q[0]) | to_short_norm(q[1]) << 16;
	words[6] = to_short_norm(q[2]) | to_short_norm(q[3]) << 16;
	words[7] = (uint32_t)splat[SPLAT_COLOUR] | (uint32_t)splat[SPLAT_COLOUR + 1] << 8 |
		(uint32_t)splat[SPLAT_COLOUR + 2] << 16 | (uint32_t)splat[SPLAT_COLOUR + 3] << 24;
}
