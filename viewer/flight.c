#include "flight.h"

#include <math.h>
#include <string.h>

// Sticks' and triggers' dead zones, our own choice: a quarter of a stick's travel and an eighth of a trigger's, inside
// which the pad reads still, so a resting pad doesn't drift the camera.
static const float stick_dead_zone = 8192.0f;
static const float trigger_dead_zone = 32.0f;
static const float stick_full = 32767.0f;
static const float trigger_full = 255.0f;
// Turning at full stick, radians a second; fast movement's multiple of the speed.
static const float yaw_rate = 2.0f;
static const float pitch_rate = 1.5f;
static const float fast_multiple = 4.0f;
static const float pi = 3.14159265f;

#ifdef VIEWER_BREAK_PITCH
// Broken on purpose: pitch free to pass straight up and down.
static const float pitch_clamp_degrees = 120.0f;
#else
static const float pitch_clamp_degrees = FLIGHT_PITCH_CLAMP_DEGREES;
#endif

float flight_degrees(float radians)
{
	return radians * 180.0f / pi;
}

// Pitch within the clamp, either way.
static float clamp_pitch(float pitch)
{
	const float clamp = pitch_clamp_degrees * pi / 180.0f;
	return fmaxf(-clamp, fminf(clamp, pitch));
}

// A stick's two axes past its dead zone, scaled so the edge of the dead zone reads 0 and full reads 1.
static void stick(int16_t raw_x, int16_t raw_y, float dead_zone, float *x, float *y)
{
	const float fx = (float)raw_x;
	const float fy = (float)raw_y;
	const float length = sqrtf(fx * fx + fy * fy);
	if (length <= dead_zone) {
		*x = 0.0f;
		*y = 0.0f;
		return;
	}
	const float scaled = (fminf(length, stick_full) - dead_zone) / (stick_full - dead_zone);
	*x = fx / length * scaled;
	*y = fy / length * scaled;
}

static float trigger(uint8_t raw)
{
	return raw > trigger_dead_zone ? ((float)raw - trigger_dead_zone) / (trigger_full - trigger_dead_zone) : 0.0f;
}

// The view's forward for a yaw and pitch: yaw 0 and pitch 0 look along -Z.
static void forward_of(float yaw, float pitch, float forward[3])
{
	forward[0] = sinf(yaw) * cosf(pitch);
	forward[1] = sinf(pitch);
	forward[2] = -cosf(yaw) * cosf(pitch);
}

static void to_start(Flight *flight)
{
	const Camera *const start = &flight->start;
	memcpy(flight->eye, start->eye, sizeof flight->eye);
	const float d[3] = { start->target[0] - start->eye[0], start->target[1] - start->eye[1],
		start->target[2] - start->eye[2] };
	const float length = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
	flight->yaw = atan2f(d[0], -d[2]);
	const float pitch = length > 0.0f ? asinf(fmaxf(-1.0f, fminf(1.0f, d[1] / length))) : 0.0f;
	flight->pitch = clamp_pitch(pitch);
#ifdef VIEWER_BREAK_START
	// Broken on purpose: Start lands a degree to the side of the start.
	flight->yaw += pi / 180.0f;
	flight->at_start = false;
#else
	flight->at_start = true;
#endif
	flight->flown = 0.0f;
	flight->turned = 0.0f;
}

void flight_begin(Flight *flight, const Camera *start, float speed)
{
	memset(flight, 0, sizeof *flight);
	flight->start = *start;
	flight->speed = speed;
	to_start(flight);
	// The flight opens exactly at the start even when Start is broken (VIEWER_BREAK=start), so that only a return
	// shows the break.
	flight->at_start = true;
}

bool flight_update(Flight *flight, const INPUT_GAMEPAD *pad, float dt)
{
	const uint16_t pressed = pad->buttons & (uint16_t)~flight->last_buttons;
	flight->last_buttons = pad->buttons;
	if (pressed & INPUT_GAMEPAD_LEFT_THUMB)
		flight->fast = !flight->fast;
	if (pressed & INPUT_GAMEPAD_START) {
		to_start(flight);
		return true;
	}

	float move_x;
	float move_y;
	float look_x;
	float look_y;
	stick(pad->thumb_lx, pad->thumb_ly, stick_dead_zone, &move_x, &move_y);
	stick(pad->thumb_rx, pad->thumb_ry, stick_dead_zone, &look_x, &look_y);
	const float rise = trigger(pad->right_trigger) - trigger(pad->left_trigger);
	if (move_x == 0.0f && move_y == 0.0f && look_x == 0.0f && look_y == 0.0f && rise == 0.0f)
		return false;

	const float yaw_step = look_x * yaw_rate * dt;
	const float old_pitch = flight->pitch;
	flight->yaw += yaw_step;
	if (flight->yaw > pi)
		flight->yaw -= 2.0f * pi;
	else if (flight->yaw < -pi)
		flight->yaw += 2.0f * pi;
	flight->pitch = clamp_pitch(flight->pitch + look_y * pitch_rate * dt);
	flight->turned += fabsf(yaw_step) + fabsf(flight->pitch - old_pitch);
	if (fabsf(flight->pitch) > flight->pitch_reached)
		flight->pitch_reached = fabsf(flight->pitch);

	// Along the view, across it on the level, and straight up or down.
	float forward[3];
	forward_of(flight->yaw, flight->pitch, forward);
	const float right[3] = { cosf(flight->yaw), 0.0f, sinf(flight->yaw) };
	const float step = flight->speed * (flight->fast ? fast_multiple : 1.0f) * dt;
	float moved = 0.0f;
	for (int i = 0; i < 3; i++) {
		const float delta = (forward[i] * move_y + right[i] * move_x + (i == 1 ? rise : 0.0f)) * step;
		flight->eye[i] += delta;
		moved += delta * delta;
	}
	flight->flown += sqrtf(moved);
	flight->at_start = false;
	return false;
}

void flight_camera(const Flight *flight, Camera *camera)
{
	*camera = flight->start;
	if (flight->at_start)
		return;
	float forward[3];
	forward_of(flight->yaw, flight->pitch, forward);
	for (int i = 0; i < 3; i++) {
		camera->eye[i] = flight->eye[i];
		camera->target[i] = flight->eye[i] + forward[i];
	}
}
