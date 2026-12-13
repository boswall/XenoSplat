// Scene files (.xsplat), version 1, as converter/FORMAT.md lays them out: checked, then expanded into Draw records.
// Each carries its Scene info, UTF-8 text after the header, padded so that the Chunks and Splats start on 16 bytes.
#ifndef SPLAT_SCENE_H
#define SPLAT_SCENE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
	// A Draw record, as the vertex shader reads it at the instance's rate: position FLOAT3 at 0, scale HALF4 at 12,
	// rotation SHORT4N (w, x, y, z) at 20, colour and opacity UBYTE4N at 28.
	DRAW_RECORD_BYTES = 32,
	DRAW_RECORD_WORDS = DRAW_RECORD_BYTES / 4,
	DRAW_POSITION_OFFSET = 0,
	DRAW_SCALE_OFFSET = 12,
	DRAW_ROTATION_OFFSET = 20,
	DRAW_COLOUR_OFFSET = 28,
	SCENE_HEADER_BYTES = 80,
	SCENE_CHUNK_BYTES = 48,
	SCENE_SPLAT_BYTES = 16,
	// The most bytes of Scene info a Scene file holds.
	SCENE_INFO_MAX_BYTES = 4096,
	SCENE_REASON_BYTES = 160,
};

typedef struct {
	uint32_t splat_count;
	float start_position[3];
	float start_target[3];
	// R, G and B in display space.
	uint8_t background[3];
	// The smallest and largest x, y and z of any Splat's position.
	float bounds_min[3];
	float bounds_max[3];
	// The file's bytes, which the Scene reads its Splats from and doesn't own.
	const uint8_t *data;
	// The Scene info within them, info_bytes of UTF-8 `key: value` lines, not NUL-terminated.
	const uint8_t *info;
	uint32_t info_bytes;
	// Where the Chunk table starts in data, after the header and the padded Scene info.
	uint32_t chunks_offset;
	uint32_t chunk_count;
	uint32_t chunk_size;
} Scene;

// The Scene's title from its Scene info, as soon as the first bytes of a Scene file hold its header and Scene info:
// false while they don't, or if it has no title. Doesn't check the rest of the file.
bool scene_title(const uint8_t *data, uint32_t bytes, char *title, size_t title_bytes);

// Checks a Scene file's magic, version, Scene info and sizes. False with the reason why for a file that doesn't match.
bool scene_parse(const uint8_t *data, uint32_t bytes, Scene *scene, char reason[SCENE_REASON_BYTES]);

// How far the Scene reaches from its Start camera, metres: the bounds' diagonal plus the Start camera's distance from
// their centre, at least a millimetre. Free flight's planes and speed scale with it.
float scene_reach(const Scene *scene);

// Chunk chunk's box: the smallest and the largest x, y and z of its Splats' positions.
void scene_chunk_box(const Scene *scene, uint32_t chunk, float box_min[3], float box_max[3]);

// Splat index's Draw record, as the words GPU memory takes, each a big-endian 32-bit store.
void scene_draw_record(const Scene *scene, uint32_t index, uint32_t words[DRAW_RECORD_WORDS]);

#endif
