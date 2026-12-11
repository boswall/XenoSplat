#include "camera.h"

#include <math.h>

// px², added to both diagonal entries of each Splat's 2D covariance (converter/FORMAT.md, "Drawing rules"). A drawing
// rule rather than the camera's, it rides in the camera's constants so that the title can be built without it
// (VIEWER_BREAK=dilation) and seen to fail.
#ifdef VIEWER_BREAK_DILATION
// Broken on purpose: no dilation, so a Splat thinner than a pixel stays too thin to colour the pixels beside it.
static const float dilation = 0.0f;
#else
static const float dilation = 0.3f;
#endif

// How far each quad reaches, as a share of where its Splat's alpha falls to 1/255 (splat.vert). A drawing choice rather
// than the camera's, it rides in the camera's constants for the same reason as the dilation (VIEWER_BREAK=reach).
#ifdef VIEWER_BREAK_REACH
// Broken on purpose: half way, so a faint Splat loses pixels well above 1/255.
static const float reach_share = 0.5f;
#else
static const float reach_share = 1.0f;
#endif

static void cross(const float a[3], const float b[3], float out[3])
{
	out[0] = a[1] * b[2] - a[2] * b[1];
	out[1] = a[2] * b[0] - a[0] * b[2];
	out[2] = a[0] * b[1] - a[1] * b[0];
}

static float dot(const float a[3], const float b[3])
{
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static bool normalise(float v[3])
{
	const float length = sqrtf(dot(v, v));
	if (!(length > 1e-6f))
		return false;
	for (int i = 0; i < 3; i++)
		v[i] /= length;
	return true;
}

// A row of the view: the axis, then its dot product with the eye negated.
static void row(const float axis[3], const float eye[3], float out[4])
{
	out[0] = axis[0];
	out[1] = axis[1];
	out[2] = axis[2];
	out[3] = -dot(axis, eye);
}

bool camera_constants(const Camera *camera, float constants[CAMERA_CONSTANT_GROUPS * 4])
{
	// Right-handed, +Y up, no roll: forward towards the target, right = forward x up, up = right x forward.
	float forward[3] = { camera->target[0] - camera->eye[0], camera->target[1] - camera->eye[1],
		camera->target[2] - camera->eye[2] };
	if (!normalise(forward))
		return false;
#ifdef VIEWER_BREAK_ROLL
	// Broken on purpose: up leans 5 degrees about Z, so every view with any part along Z rolls.
	static const float world_up[3] = { 0.0871557f, 0.9961947f, 0.0f };
#else
	static const float world_up[3] = { 0.0f, 1.0f, 0.0f };
#endif
	float right[3];
	cross(forward, world_up, right);
	if (!normalise(right))
		return false;
	float up[3];
	cross(right, forward, up);
	float focal = (float)camera->height / 2.0f / tanf(camera->fov_y * 3.14159265f / 360.0f);
#ifdef VIEWER_BREAK_FOCAL
	// Broken on purpose: the projection a quarter too wide, so the Splat lands bigger than the Reference render.
	focal *= 1.25f;
#endif
	row(right, camera->eye, constants);
	row(up, camera->eye, constants + 4);
	row(forward, camera->eye, constants + 8);
	constants[12] = focal;
	constants[13] = (float)camera->width;
	constants[14] = (float)camera->height;
	constants[15] = 0.0f;
	constants[16] = camera->near;
	constants[17] = camera->far;
	constants[18] = dilation;
	constants[19] = reach_share;
	return true;
}
