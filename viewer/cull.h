// Chunk culling: which Chunks can hold a Splat the camera draws. The drawing rules (converter/FORMAT.md, "Drawing
// rules") draw a Splat only if its centre lies strictly between the near and far planes and inside the frustum widened
// FRUSTUM_MARGIN times (splat.vert); a Chunk's box holds its Splats' centres, so a Chunk whose box lies wholly outside
// one of those planes draws nothing, and culling it changes no pixel.
#ifndef SPLAT_CULL_H
#define SPLAT_CULL_H

#include <stdbool.h>
#include <stdint.h>

#include "camera.h"

// A Chunk's box: the smallest and largest x, y and z of its Splats' centres.
typedef struct {
	float min[3];
	float max[3];
} ChunkBox;

// Sets visible[c] for each of the count boxes whether that Chunk can draw a Splat from camera, and returns how many
// can. Every Chunk counts as visible from a camera that can't be drawn from.
uint32_t cull_chunks(const ChunkBox *boxes, uint32_t count, const Camera *camera, bool *visible);

#endif
