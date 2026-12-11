#include "cull.h"

#include <math.h>

// splat.vert's FRUSTUM_MARGIN: how far past the frame's edges, as a multiple of its half-extent, a Splat's centre may
// lie and still be drawn.
#ifdef VIEWER_BREAK_CULL
// Broken on purpose: the frustum not widened, so Chunks just off the frame, whose Splats reach into it, are culled.
static const float frustum_margin = 1.0f;
#else
static const float frustum_margin = 1.3f;
#endif

// How far a box must lie past a plane to be culled, as a share of the sizes compared, the eye's and the corner's
// distances from the origin among them: float rounding in the Draw records' positions and the shader's sums, which
// work from the origin (splat.vert), stays far below it, so a Chunk on a plane is kept however far out the Scene lies.
static const float plane_slack = 1e-4f;

enum {
	// Near, far, then the frustum's right, left, top and bottom sides.
	PLANES = 6,
};

// A plane a Splat's centre p must not lie past to be drawn: dot(normal, p - eye) + offset >= 0 inside.
typedef struct {
	float normal[3];
	float offset;
} Plane;

// Whether the box lies wholly past the plane: the most of dot(normal, p - eye) + offset over its corners is below 0,
// by more than the slack.
static bool past(const Plane *plane, const ChunkBox *box, const float eye[3])
{
	float most = plane->offset;
	float size = fabsf(plane->offset);
	for (uint32_t i = 0; i < 3; i++) {
		const float n = plane->normal[i];
		const float far_corner = n >= 0.0f ? box->max[i] : box->min[i];
		most += n * (far_corner - eye[i]);
		size += fabsf(n) * (fabsf(far_corner) + fabsf(eye[i]));
	}
	return most < -plane_slack * (size + 1e-3f);
}

uint32_t cull_chunks(const ChunkBox *boxes, uint32_t count, const Camera *camera, bool *visible)
{
	float constants[CAMERA_CONSTANT_GROUPS * 4];
	if (!camera_constants(camera, constants)) {
		for (uint32_t c = 0; c < count; c++)
			visible[c] = true;
		return count;
	}
	// The constants' rows: right, up and forward, then the focal length in pixels and the frame's size.
	const float *const right = constants;
	const float *const up = constants + 4;
	const float *const forward = constants + 8;
	const float focal = constants[12];
	// Drawn only if |x| <= across * d and |y| <= down * d, with x, y and d along right, up and forward.
	const float across = frustum_margin * 0.5f * (float)camera->width / focal;
	const float down = frustum_margin * 0.5f * (float)camera->height / focal;
	Plane planes[PLANES] = {
		{ { forward[0], forward[1], forward[2] }, -camera->near },
		{ { -forward[0], -forward[1], -forward[2] }, camera->far },
	};
	for (uint32_t i = 0; i < 3; i++) {
		planes[2].normal[i] = across * forward[i] - right[i];
		planes[3].normal[i] = across * forward[i] + right[i];
		planes[4].normal[i] = down * forward[i] - up[i];
		planes[5].normal[i] = down * forward[i] + up[i];
	}
	uint32_t kept = 0;
	for (uint32_t c = 0; c < count; c++) {
		bool inside = true;
		for (uint32_t p = 0; p < PLANES && inside; p++)
			inside = !past(&planes[p], &boxes[c], camera->eye);
		visible[c] = inside;
		kept += inside;
	}
	return kept;
}
