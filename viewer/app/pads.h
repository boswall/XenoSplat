// The controllers, as one pad: whichever is connected works, so nobody has to find controller 1.
#ifndef SPLAT_PADS_H
#define SPLAT_PADS_H

#include "xsdk/kernel.h"

// Every connected controller's state, merged into pad: the buttons any of them holds, and on each stick axis and
// trigger whichever is furthest from rest. All zeros with none connected.
void pads_read(INPUT_GAMEPAD *pad);

#endif
