// Free flight: the camera the pad flies. Left stick moves along the view and across it, right stick turns (yaw and
// pitch, pitch clamped short of straight up and down, never a roll), the triggers move down and up, clicking the left
// stick toggles fast movement, and Start returns to the Start camera exactly.
#ifndef SPLAT_FLIGHT_H
#define SPLAT_FLIGHT_H

#include <stdbool.h>
#include <stdint.h>

#include "camera.h"
#include "xsdk/kernel.h"

typedef struct {
	// Where the flight began, and where Start returns to: drawn as it is, not rebuilt from yaw and pitch.
	Camera start;
	bool at_start;
	float eye[3];
	// Radians: yaw about +Y, 0 looking along -Z; pitch up from level.
	float yaw;
	float pitch;
	// Metres a second at full stick, and whether the fast toggle is on.
	float speed;
	bool fast;
	uint16_t last_buttons;
	// What the pad has done since the last return to the start: the distance flown and the angle turned, radians.
	float flown;
	float turned;
	// The largest pitch either way the flight has reached, radians.
	float pitch_reached;
} Flight;

// Pitch stops here either way, degrees: short of straight up and down, where the view has no right.
#define FLIGHT_PITCH_CLAMP_DEGREES 89.0f

// Radians in degrees.
float flight_degrees(float radians);

// Begins at start, moving at speed metres a second at full stick.
void flight_begin(Flight *flight, const Camera *start, float speed);
// One frame of dt seconds under the pad. Returns whether Start returned the flight to the start this frame.
bool flight_update(Flight *flight, const INPUT_GAMEPAD *pad, float dt);
// The camera to draw this frame from.
void flight_camera(const Flight *flight, Camera *camera);

#endif
