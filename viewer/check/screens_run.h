// The screens run: with screens.txt beside it, the Check title drives the Viewer's screens (screens.h) with scripted
// pad input and a clock it steps a frame at a time, and checks what they show, as pixels of the resolved frame and as
// the screens' state. It needs beside the title:
// - no screens_missing folder, whose message it checks;
// - screens_empty, which it makes if it isn't there, holding no Scene file, whose message it checks;
// - scenes/, holding grid.xsplat, Many.xsplat, one_splat.xsplat, Overlap.XSPLAT and truncated.xsplat (a Scene file cut
//   short, as assets/test/broken_truncated.xsplat), which it checks the browser lists in that order, and
//   one_splat.pixels and Overlap.pixels, which it checks those two Scenes against as it loads them, pauses, returns to
//   the Start camera, switches between them and fails to load the broken one. Other files and folders in it are
//   skipped, so a folder named sub.xsplat and a notes.txt check that they are.
// It deletes settings.txt beside it at its start, then writes it to check the Stats overlay starts at the level the file
// holds.
#ifndef SPLAT_SCREENS_RUN_H
#define SPLAT_SCREENS_RUN_H

#include <stdbool.h>

#include "core.h"

// Whether screens.txt beside the title asks for a screens run.
bool screens_run_asked(void);
// Runs the script, the GPU, text and presenting open. Returns whether it ran to its end, each step checked.
bool screens_run(const Core *core);

#endif
