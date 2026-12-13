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
	HEADER_INFO_BYTES = 20,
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

// The Scene info's bytes and the zeros after it, up to the next 16 bytes.
static uint32_t padded(uint32_t info_bytes)
{
	return (info_bytes + 15) / 16 * 16;
}

static size_t splats_offset(const Scene *scene)
{
	return scene->chunks_offset + (size_t)scene->chunk_count * SCENE_CHUNK_BYTES;
}

// Whether text is UTF-8 as RFC 3629 has it, with no NUL: no overlong forms, no surrogates, nothing past U+10FFFF.
// False with the offset of the first byte that isn't in at.
static bool utf8_text(const uint8_t *text, uint32_t bytes, uint32_t *at)
{
	for (uint32_t i = 0; i < bytes;) {
		*at = i;
		const uint8_t lead = text[i];
		uint32_t length;
		uint32_t code;
		uint32_t least;
		if (lead == 0)
			return false;
		if (lead < 0x80) {
			i++;
			continue;
		}
		if ((lead & 0xE0) == 0xC0) {
			length = 2;
			code = lead & 0x1F;
			least = 0x80;
		} else if ((lead & 0xF0) == 0xE0) {
			length = 3;
			code = lead & 0x0F;
			least = 0x800;
		} else if ((lead & 0xF8) == 0xF0) {
			length = 4;
			code = lead & 0x07;
			least = 0x10000;
		} else {
			return false;
		}
		if (bytes - i < length)
			return false;
		for (uint32_t k = 1; k < length; k++) {
			if ((text[i + k] & 0xC0) != 0x80)
				return false;
			code = code << 6 | (text[i + k] & 0x3F);
		}
		if (code < least || code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF))
			return false;
		i += length;
	}
	return true;
}

// Whether UTF-8 text is Scene info's lines (converter/FORMAT.md): each ended by a newline, with no carriage return,
// each `key: value` with a key of lower-case letters and underscores, or after the first a value's next line, starting
// with a space. False with the number of the first line that isn't, from 1, in line.
static bool info_lines(const uint8_t *text, uint32_t bytes, uint32_t *line)
{
	*line = 1;
	if (bytes == 0 || text[bytes - 1] != '\n')
		return false;
	for (uint32_t i = 0; i < bytes; (*line)++) {
		uint32_t end = i;
		while (text[end] != '\n') {
			if (text[end] == '\r')
				return false;
			end++;
		}
		if (text[i] == ' ' && *line > 1) {
			i = end + 1;
			continue;
		}
		uint32_t at = i;
		while (at < end && ((text[at] >= 'a' && text[at] <= 'z') || text[at] == '_'))
			at++;
		if (at == i || end - at < 2 || text[at] != ':' || text[at + 1] != ' ')
			return false;
		i = end + 1;
	}
	return true;
}

// Checks the Scene info the header says follows it, and its padding. False with the reason why.
static bool check_info(const uint8_t *data, uint32_t bytes, uint32_t info_bytes, char reason[SCENE_REASON_BYTES])
{
#ifdef VIEWER_BREAK_LAYOUT
	// Broken on purpose: no Scene info taken as the layout before it, which then loads.
	if (info_bytes == 0)
		return true;
#endif
	if (info_bytes == 0) {
		snprintf(reason, SCENE_REASON_BYTES, "it's the layout before Scene info; convert its Source again");
		return false;
	}
	if (info_bytes > SCENE_INFO_MAX_BYTES) {
		snprintf(reason, SCENE_REASON_BYTES, "Scene info of %u bytes, over the %u a Scene file holds",
			(unsigned)info_bytes, (unsigned)SCENE_INFO_MAX_BYTES);
		return false;
	}
	if ((uint64_t)bytes < (uint64_t)SCENE_HEADER_BYTES + padded(info_bytes)) {
		snprintf(reason, SCENE_REASON_BYTES, "Scene info of %u bytes runs past the file's end", (unsigned)info_bytes);
		return false;
	}
	uint32_t at = 0;
	if (!utf8_text(data + SCENE_HEADER_BYTES, info_bytes, &at)) {
		snprintf(reason, SCENE_REASON_BYTES, "Scene info isn't UTF-8 text (byte %u)", (unsigned)at);
		return false;
	}
	if (!info_lines(data + SCENE_HEADER_BYTES, info_bytes, &at)) {
		snprintf(reason, SCENE_REASON_BYTES, "Scene info line %u isn't `key: value` ended by a newline", (unsigned)at);
		return false;
	}
	for (uint32_t i = info_bytes; i < padded(info_bytes); i++) {
		if (data[SCENE_HEADER_BYTES + i] != 0) {
			snprintf(reason, SCENE_REASON_BYTES, "the padding after the Scene info isn't zeros");
			return false;
		}
	}
	return true;
}

bool scene_head(const uint8_t *data, uint32_t bytes, SceneHead *head)
{
	if (bytes < SCENE_HEADER_BYTES || memcmp(data, "XSPL", 4) != 0 || u32_at(data, HEADER_VERSION) != VERSION)
		return false;
	const uint32_t info_bytes = u32_at(data, HEADER_INFO_BYTES);
	char reason[SCENE_REASON_BYTES];
	if (!check_info(data, bytes, info_bytes, reason))
		return false;
	*head = (SceneHead){ .splat_count = u32_at(data, HEADER_SPLAT_COUNT),
		.info = data + SCENE_HEADER_BYTES,
		.info_bytes = info_bytes };
	return true;
}

// Copies length bytes of text to value at *at, as many whole UTF-8 characters as fit with the terminator. Once one
// is cut short, *full is set and nothing more is copied, so that a value never skips text in its middle.
static void append(char *value, size_t bytes, size_t *at, bool *full, const uint8_t *text, size_t length)
{
	if (*full)
		return;
	size_t take = length < bytes - 1 - *at ? length : bytes - 1 - *at;
	if (take < length) {
		*full = true;
		while (take > 0 && (text[take] & 0xC0) == 0x80)
			take--;
	}
	memcpy(value + *at, text, take);
	*at += take;
	value[*at] = '\0';
}

bool scene_info_value(const uint8_t *info, uint32_t info_bytes, const char *key, char *value, size_t bytes)
{
	value[0] = '\0';
	const size_t key_length = strlen(key);
	bool found = false;
	bool full = false;
	size_t at = 0;
	for (uint32_t i = 0; i < info_bytes;) {
		const uint8_t *const line = info + i;
		const uint8_t *const newline = memchr(line, '\n', info_bytes - i);
		const uint32_t length = newline ? (uint32_t)(newline - line) : info_bytes - i;
		i += length + 1;
		if (found) {
			// A line starting with a space continues the value; any other ends it.
			if (length == 0 || line[0] != ' ')
				break;
			append(value, bytes, &at, &full, (const uint8_t *)"\n", 1);
			append(value, bytes, &at, &full, line + 1, length - 1);
		} else if (length >= key_length + 2 && memcmp(line, key, key_length) == 0 && line[key_length] == ':' &&
			line[key_length + 1] == ' ') {
			found = true;
			append(value, bytes, &at, &full, line + key_length + 2, length - key_length - 2);
		}
	}
	return found;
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
		snprintf(reason, SCENE_REASON_BYTES, "it isn't a Scene file: its magic is %02X %02X %02X %02X", data[0],
			data[1], data[2], data[3]);
		return false;
	}
	const uint32_t version = u32_at(data, HEADER_VERSION);
	if (version != VERSION) {
		snprintf(reason, SCENE_REASON_BYTES, "its layout is version %u, and XenoSplat reads version %u",
			(unsigned)version, (unsigned)VERSION);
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
	const uint32_t info_bytes = u32_at(data, HEADER_INFO_BYTES);
	if (!check_info(data, bytes, info_bytes, reason))
		return false;
	scene->chunks_offset = SCENE_HEADER_BYTES + padded(info_bytes);
	scene->chunk_count = chunk_count;
	const uint64_t expected = splats_offset(scene) + (uint64_t)splat_count * SCENE_SPLAT_BYTES;
	if (bytes != expected) {
		snprintf(reason, SCENE_REASON_BYTES, "%s: %u bytes, the header says %llu",
			bytes < expected ? "it's cut short" : "it's longer than its header says", (unsigned)bytes,
			(unsigned long long)expected);
		return false;
	}
	for (uint32_t c = 0; c < chunk_count; c++) {
		const size_t at = scene->chunks_offset + (size_t)c * SCENE_CHUNK_BYTES;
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
	scene->chunk_size = chunk_size;
	scene->data = data;
	scene->info = data + SCENE_HEADER_BYTES;
	scene->info_bytes = info_bytes;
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
	const size_t at = scene->chunks_offset + (size_t)chunk * SCENE_CHUNK_BYTES;
	for (int i = 0; i < 3; i++) {
		box_min[i] = f32_at(scene->data, at + CHUNK_BOX_MIN + 4 * (size_t)i);
		box_max[i] = f32_at(scene->data, at + CHUNK_BOX_MAX + 4 * (size_t)i);
	}
}

void scene_draw_record(const Scene *scene, uint32_t index, uint32_t words[DRAW_RECORD_WORDS])
{
	const uint8_t *const data = scene->data;
	const size_t chunk = scene->chunks_offset + (size_t)(index / scene->chunk_size) * SCENE_CHUNK_BYTES;
	const uint8_t *const splat = data + splats_offset(scene) + (size_t)index * SCENE_SPLAT_BYTES;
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
