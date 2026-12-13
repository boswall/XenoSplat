// XenoSplat, the Viewer: it opens on the browser of the Scenes folder beside it, flies through the Scene chosen, and
// ends on Back in the browser (screens.h). It holds no checks: the Check title (../check) proves what it draws.
//
// Its log: its start, with the version and build; each load, with the Scene's name, Splat count and time taken; and
// every failure, with its call and status. Nothing periodic, as a log line on a USB stick costs about 71 ms.

#include <stdio.h>

#include "build_info.h"
#include "core.h"
#include "pads.h"
#include "perf.h"
#include "screens.h"
#include "xsdk/gpu.h"
#include "xsdk/kernel.h"
#include "xsdk/log.h"
#include "xsdk/present.h"
#include "xsdk/splash.h"
#include "xsdk/text.h"

enum {
	SPLASH_MS = 2000,
	BUFFERS = 2,
	SWAP_INTERVAL = 1,
	// The Guide's first opening held a frame up 2.7 s (xsdk docs/HARDWARE.md, "The Guide, milestone 37").
	BEGIN_TIMEOUT_MS = 5000,
};

// The Scenes folder, beside the title.
static const char scenes_folder[] = "scenes";

// Runs the screens until Back ends them. False if a frame couldn't be begun.
static bool run(Screens *screens)
{
	for (;;) {
		ScreensInput input = { .seconds = 0.0 };
		pads_read(&input.pad);
		uint64_t before_us = 0;
		if (perf_now_us(&before_us))
			input.seconds = (double)before_us / 1e6;
		const ScreensEvents events = screens_update(screens, &input);
		if (events.ended)
			return true;
		if (events.loaded) {
			uint64_t after_us = before_us;
			perf_now_us(&after_us);
			const CoreScene *const scene = screens_scene(screens);
			xsdk_log_write("splat: loaded %s: %u Splats in %u ms", scene->name, (unsigned)scene->splat_count,
				(unsigned)((after_us - before_us) / 1000));
		}
		uint32_t address;
		const NTSTATUS status = xsdk_present_begin(&address, BEGIN_TIMEOUT_MS);
		if (!NT_SUCCESS(status)) {
			xsdk_log_write("splat: xsdk_present_begin failed: 0x%08X", (unsigned)status);
			return false;
		}
		screens_draw(screens, false);
		// Copies the frame into the front buffer, then clears eDRAM for the next one.
		xsdk_gpu_resolve(address, CORE_FRAME_WIDTH, CORE_FRAME_HEIGHT, screens_background(screens));
		xsdk_present_end();
	}
}

int main(void)
{
	xsdk_log_write("splat: XenoSplat %s, %s, built %s", XENOSPLAT_VERSION, build_commit, build_time);
	const NTSTATUS splash = xsdk_splash_show(SPLASH_MS);
	if (!NT_SUCCESS(splash))
		xsdk_log_write("splat: xsdk_splash_show failed: 0x%08X", (unsigned)splash);
	NTSTATUS status = xsdk_gpu_open();
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: xsdk_gpu_open failed: 0x%08X", (unsigned)status);
		return 1;
	}
	// Big: the Screens hold the Scene's state, so they stay off the stack.
	static Core core;
	static Screens screens;
	bool ran = false;
	status = core_open(&core);
	if (NT_SUCCESS(status)) {
		status = xsdk_text_open();
		if (!NT_SUCCESS(status)) {
			xsdk_log_write("splat: xsdk_text_open failed: 0x%08X", (unsigned)status);
		} else {
			uint32_t width = 0;
			uint32_t height = 0;
			status = xsdk_present_open(XSDK_DISPLAY_720P, BUFFERS, SWAP_INTERVAL, &width, &height);
			if (!NT_SUCCESS(status)) {
				xsdk_log_write("splat: xsdk_present_open failed: 0x%08X", (unsigned)status);
			} else if (width != CORE_FRAME_WIDTH || height != CORE_FRAME_HEIGHT) {
				xsdk_log_write("splat: the display gave %ux%u, not %ux%u", (unsigned)width, (unsigned)height,
					(unsigned)CORE_FRAME_WIDTH, (unsigned)CORE_FRAME_HEIGHT);
				xsdk_present_close();
			} else {
				screens_open(&screens, &core, scenes_folder);
				ran = run(&screens);
				// The Scene's teardown waits for the GPU and stops the sort's workers before freeing.
				screens_close(&screens);
				xsdk_present_close();
			}
			xsdk_text_close();
		}
		core_close(&core);
	}
	status = xsdk_gpu_close();
	if (!NT_SUCCESS(status))
		xsdk_log_write("splat: xsdk_gpu_close failed: 0x%08X", (unsigned)status);
	return ran ? 0 : 1;
}
