#include "pads.h"

#include <stdlib.h>

enum {
	// The users a console takes, each a controller (xsdk docs/GUIDE.md: XamInputGetState's first argument).
	PADS = 4,
};

// Whichever of a and b is further from rest.
static int16_t further(int16_t a, int16_t b)
{
	return abs(b) > abs(a) ? b : a;
}

void pads_read(INPUT_GAMEPAD *pad)
{
	*pad = (INPUT_GAMEPAD){ 0 };
	for (uint32_t user = 0; user < PADS; user++) {
		INPUT_STATE state = { 0 };
		// A controller that isn't connected answers 0x48F (ERROR_DEVICE_NOT_CONNECTED), which is no failure here.
		if (XamInputGetState(user, 0, &state) != ERROR_SUCCESS)
			continue;
		const INPUT_GAMEPAD *const one = &state.gamepad;
		pad->buttons |= one->buttons;
		pad->left_trigger = one->left_trigger > pad->left_trigger ? one->left_trigger : pad->left_trigger;
		pad->right_trigger = one->right_trigger > pad->right_trigger ? one->right_trigger : pad->right_trigger;
		pad->thumb_lx = further(pad->thumb_lx, one->thumb_lx);
		pad->thumb_ly = further(pad->thumb_ly, one->thumb_ly);
		pad->thumb_rx = further(pad->thumb_rx, one->thumb_rx);
		pad->thumb_ry = further(pad->thumb_ry, one->thumb_ry);
	}
}
