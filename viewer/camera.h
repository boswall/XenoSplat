// The camera the Splats are drawn from, as splat.vert's push constants take it (converter/FORMAT.md, "Drawing rules").
#ifndef SPLAT_CAMERA_H
#define SPLAT_CAMERA_H

#include <stdbool.h>
#include <stdint.h>

enum {
	// splat.vert's Camera block: right, up, forward, frame, clip (near, far, dilation, reach share).
	CAMERA_CONSTANT_GROUPS = 5,
};

typedef struct {
	float eye[3];
	float target[3];
	// Vertical, degrees.
	float fov_y;
	float near;
	float far;
	uint32_t width;
	uint32_t height;
} Camera;

// The vertex shader's constants for the camera, 4 floats a group. False if the camera looks straight up or down,
// where +Y can't be its up.
bool camera_constants(const Camera *camera, float constants[CAMERA_CONSTANT_GROUPS * 4]);

#endif
