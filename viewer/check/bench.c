#include "bench.h"

#include <math.h>
#include <stdio.h>

static const float pi = 3.14159265f;

#ifdef VIEWER_BREAK_BENCH
// Broken on purpose: the orbit turns only half way round (the Benchmark's whole-orbit check fails).
static const float orbit_turns = 0.5f;
#else
static const float orbit_turns = 1.0f;
#endif

bool bench_parse(const uint8_t *text, uint32_t bytes, uint32_t *seconds, char reason[BENCH_REASON_BYTES])
{
	uint32_t length = 0;
	while (length < bytes && text[length] != '\r' && text[length] != '\n')
		length++;
	uint32_t first = 0;
	while (first < length && (text[first] == ' ' || text[first] == '\t'))
		first++;
	while (length > first && (text[length - 1] == ' ' || text[length - 1] == '\t'))
		length--;
	if (first == length) {
		*seconds = BENCH_DEFAULT_SECONDS;
		return true;
	}
	uint32_t value = 0;
	for (uint32_t i = first; i < length; i++) {
		if (text[i] < '0' || text[i] > '9' || value > BENCH_MAX_SECONDS) {
			value = 0;
			break;
		}
		value = value * 10 + (uint32_t)(text[i] - '0');
	}
	if (value < 1 || value > BENCH_MAX_SECONDS) {
		snprintf(reason, BENCH_REASON_BYTES, "its first line isn't empty or a whole number of seconds from 1 to %u",
			(unsigned)BENCH_MAX_SECONDS);
		return false;
	}
	*seconds = value;
	return true;
}

void bench_orbit(const Camera *start, float share, Camera *camera)
{
	*camera = *start;
	const float angle = 2.0f * pi * orbit_turns * share;
	const float across = sinf(pi * share);
	const float distance = 1.0f - (1.0f - BENCH_CLOSEST_SHARE) * across * across;
	const float dx = start->eye[0] - start->target[0];
	const float dy = start->eye[1] - start->target[1];
	const float dz = start->eye[2] - start->target[2];
	const float c = cosf(angle);
	const float s = sinf(angle);
	// Turned about +Y, then drawn in towards the target.
	camera->eye[0] = start->target[0] + distance * (c * dx + s * dz);
	camera->eye[1] = start->target[1] + distance * dy;
	camera->eye[2] = start->target[2] + distance * (c * dz - s * dx);
}

float bench_turn(const Camera *from, const Camera *to)
{
	const float a = atan2f(from->eye[0] - from->target[0], from->eye[2] - from->target[2]);
	const float b = atan2f(to->eye[0] - to->target[0], to->eye[2] - to->target[2]);
	float turn = b - a;
	if (turn > pi)
		turn -= 2.0f * pi;
	else if (turn < -pi)
		turn += 2.0f * pi;
	return turn;
}
