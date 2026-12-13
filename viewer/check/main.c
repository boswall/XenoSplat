// splat_check: the Check title, built from the drawing core (core.h) that draws Scenes for the Viewer. It loads the
// Scene named by scene.txt, or else the only .xsplat beside it, and draws its Splats as instanced quads, blended back
// to front with premultiplied alpha over the Scene's background. With an expected-pixels file beside the Scene file
// (the Scene file's name with .pixels for .xsplat) it draws from that file's camera and checks its pixels, then tears
// the Scene down, loads it again and checks the same pixels. Otherwise, with bench.txt beside it, it runs a
// Benchmark: a fixed orbit from the Start camera, timed, ending in one bench: line (bench.h); and without, the pad
// flies the camera from the Start camera. It runs until Back, or until the title is left through the Guide's Xbox Home.
//
// A Scene that can't be found, read or drawn logs one FAIL line with the reason and status, and shows a plain error
// screen saying so until Back; the title checks that screen's pixels as it checks a Scene's.
//
// Worker threads sort the Splats back to front into one of two instance buffers whenever the camera turns, and the
// drawing thread draws from the latest one done (sort.h).

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bench.h"
#include "build_info.h"
#include "camera.h"
#include "core.h"
#include "files.h"
#include "flight.h"
#include "perf.h"
#include "pixels.h"
#include "scene.h"
#include "sort.h"
#include "xsdk/gpu.h"
#include "xsdk/kernel.h"
#include "xsdk/log.h"
#include "xsdk/present.h"
#include "xsdk/splash.h"
#include "xsdk/text.h"
#include "xsdk/texture.h"

enum {
	SPLASH_MS = 2000,
	BUFFERS = 2,
	SWAP_INTERVAL = 1,
	// The Guide's first opening held a frame up 2.7 s (xsdk docs/HARDWARE.md, "The Guide, milestone 37").
	BEGIN_TIMEOUT_MS = 5000,
	FENCE_TIMEOUT_MS = 1000,
	FRAME_WIDTH = CORE_FRAME_WIDTH,
	FRAME_HEIGHT = CORE_FRAME_HEIGHT,
	SCENE_TXT_BYTES = 1024,
	BENCH_TXT_BYTES = 1024,
	// The display's refresh, frames a second: a Benchmark keeps room for this many frames a second of its orbit, and
	// a second over.
	REFRESH_HZ = 60,
	MAX_TOLERANCE = 255,
	// A load failure as its FAIL line names it: what failed, the reason and the status.
	ERROR_BYTES = CORE_ERROR_BYTES,
	// The error screen: a plain background, a heading, the failure, and how to leave. Its text starts at ERROR_LEFT
	// and the failure's lines wrap within ERROR_COLUMNS cells at scale 1.
	ERROR_BACKGROUND_ARGB = 0xFF301010,
	ERROR_TEXT_ARGB = 0xFFFFFFFF,
	ERROR_LEFT = 64,
	ERROR_HEADING_TOP = 200,
	ERROR_HEADING_SCALE = 3,
	ERROR_DETAIL_TOP = 300,
	ERROR_COLUMNS = (FRAME_WIDTH - 2 * ERROR_LEFT) / XSDK_TEXT_CELL_WIDTH,
	ERROR_BACK_TOP = 480,
	ERROR_BACK_SCALE = 2,
	// The build's label, in the bottom-left corner from frame 2, once the checks have looked at frame 1.
	LABEL_LEFT = 16,
	LABEL_TOP = FRAME_HEIGHT - 16 - XSDK_TEXT_CELL_HEIGHT,
	LABEL_ARGB = 0xFF909090,
	LABEL_FIRST_FRAME = 2,
	LABEL_BYTES = 96,
	// A check run tears its Scene down and loads it again before this frame, and checks it.
	RELOAD_FRAME = 2,
};

static const char error_heading[] = "The Scene can't be shown";
static const char error_back[] = "Press Back to quit.";

// A frame's time step is capped, so that a stall doesn't throw the camera far.
static const float max_step_s = 0.1f;
// The camera's right axis may lean this far from level before it counts as a roll (float rounding is far below it).
static const float max_level_error = 1e-5f;
// A Benchmark's eye must turn a whole turn about the target, and end this close to the Start camera's eye, as a share
// of its distance from the target.
static const float orbit_turn_error = 1e-3f;
static const float orbit_end_error = 1e-3f;

// What this launch draws: the Scene, the camera, and the pixels to check if this is a check launch.
typedef struct {
	char name[FILES_NAME_BYTES];
	// The Scene, which core_load fills.
	CoreScene *scene;
	uint8_t *pixels_data;
	ExpectedPixels expected;
	bool checking;
	// A Benchmark's seconds, from bench.txt; 0 for none.
	uint32_t bench_seconds;
	// The camera the launch opens at: the Start camera, or a check run's.
	Camera camera;
	// Why the Scene can't be drawn, for the error screen; empty while it can.
	char error[ERROR_BYTES];
} Launch;

// The checks, below main.
static bool check_frame(const Launch *launch, uint32_t address, const char *when);
static bool check_error_screen(uint32_t address);
static void check(const char *name, bool passed);
static int finish(int status);

// Logs a failure that stops the Scene being drawn as one FAIL line, with its reason and status, and keeps it for the
// error screen. Returns false, for the caller to return. The status is the failed call's; where no call returned one
// (a file that doesn't parse, a bad scene.txt, a camera that can't be drawn from, xsdk_gpu_alloc's NULL), it is the NT
// status that names the failure, chosen by the title.
static bool load_failed(Launch *launch, const char *what, const char *reason, NTSTATUS status)
{
	snprintf(launch->error, sizeof launch->error, "%s: %s: 0x%08X", what, reason, (unsigned)status);
	check(launch->error, false);
	return false;
}

// Loads the Scene file named launch->name through the core, as a check that passes or fails.
static bool load_scene(Launch *launch)
{
	if (!core_load(launch->scene, launch->name, launch->error)) {
		check(launch->error, false);
		return false;
	}
	char what[FILES_NAME_BYTES + 16];
	snprintf(what, sizeof what, "%s loaded", launch->name);
	check(what, true);
	return true;
}

// The Scene file's name: scene.txt's first line, or else the only .xsplat beside the title.
static bool find_scene(Launch *launch)
{
	uint8_t *text;
	uint32_t bytes;
	NTSTATUS status = files_read("scene.txt", SCENE_TXT_BYTES, &text, &bytes);
	if (NT_SUCCESS(status)) {
		uint32_t length = 0;
		while (length < bytes && text[length] != '\r' && text[length] != '\n')
			length++;
		while (length > 0 && (text[length - 1] == ' ' || text[length - 1] == '\t'))
			length--;
		const bool relative = length > 0 && length < FILES_NAME_BYTES && text[0] != '/' && text[0] != '\\' &&
			!memchr(text, ':', length);
		if (relative) {
			memcpy(launch->name, text, length);
			launch->name[length] = '\0';
			xsdk_log_write("splat: scene.txt names %s", launch->name);
		}
		free(text);
		if (!relative) {
			char reason[64];
			snprintf(reason, sizeof reason, "its first line isn't a relative path under %u bytes",
				(unsigned)FILES_NAME_BYTES);
			return load_failed(launch, "scene.txt names a Scene file", reason, STATUS_OBJECT_NAME_INVALID);
		}
		check("scene.txt names a Scene file", true);
		return true;
	}
	if (status != STATUS_OBJECT_NAME_NOT_FOUND)
		return load_failed(launch, "scene.txt read", files_read_failure(status), status);
	status = files_find_only(".xsplat", launch->name);
	if (NT_SUCCESS(status)) {
		xsdk_log_write("splat: no scene.txt; %s is the only .xsplat", launch->name);
		return true;
	}
	const char *const reason = status == STATUS_OBJECT_NAME_NOT_FOUND ? "no scene.txt and no .xsplat beside the title"
		: status == STATUS_OBJECT_NAME_COLLISION ? "no scene.txt, and more than one .xsplat beside the title"
							 : "the title's folder can't be listed";
	return load_failed(launch, "a Scene file was found", reason, status);
}

// The expected-pixels file beside the Scene file makes this a check run, drawn from its camera.
static bool load_expected_pixels(Launch *launch)
{
	char pixels_name[FILES_NAME_BYTES + 8];
	size_t stem = strlen(launch->name);
	static const char suffix[] = ".xsplat";
	if (stem >= sizeof suffix - 1 && strcmp(launch->name + stem - (sizeof suffix - 1), suffix) == 0)
		stem -= sizeof suffix - 1;
	snprintf(pixels_name, sizeof pixels_name, "%.*s.pixels", (int)stem, launch->name);
	char what[sizeof pixels_name + 16];
	snprintf(what, sizeof what, "%s loaded", pixels_name);
	uint32_t bytes;
	const NTSTATUS status = files_read(pixels_name, PIXELS_MAX_BYTES, &launch->pixels_data, &bytes);
	if (status == STATUS_OBJECT_NAME_NOT_FOUND) {
		xsdk_log_write("splat: no %s, so no check run; drawing from the Start camera", pixels_name);
		return true;
	}
	if (!NT_SUCCESS(status))
		return load_failed(launch, what, files_read_failure(status), status);
	char reason[PIXELS_REASON_BYTES];
	if (!pixels_parse(launch->pixels_data, bytes, &launch->expected, reason))
		return load_failed(launch, what, reason, CORE_FILE_CORRUPT);
	const ExpectedPixels *const expected = &launch->expected;
	const Camera *const camera = &expected->camera;
	if (camera->width != FRAME_WIDTH || camera->height != FRAME_HEIGHT || expected->tolerance > MAX_TOLERANCE) {
		snprintf(reason, sizeof reason, "a %ux%u frame within %u, where the title draws %ux%u",
			(unsigned)camera->width, (unsigned)camera->height, (unsigned)expected->tolerance, (unsigned)FRAME_WIDTH,
			(unsigned)FRAME_HEIGHT);
		return load_failed(launch, what, reason, CORE_FILE_CORRUPT);
	}
	for (uint32_t i = 0; i < expected->pixel_count; i++) {
		const ExpectedPixel pixel = pixels_at(expected, i);
		if (pixel.x >= FRAME_WIDTH || pixel.y >= FRAME_HEIGHT) {
			snprintf(reason, sizeof reason, "pixel %u at (%u, %u) is outside the frame", (unsigned)i,
				(unsigned)pixel.x, (unsigned)pixel.y);
			return load_failed(launch, what, reason, CORE_FILE_CORRUPT);
		}
	}
	xsdk_log_write("splat: %s: %u pixels from (%.3f, %.3f, %.3f) towards (%.3f, %.3f, %.3f)", pixels_name,
		(unsigned)expected->pixel_count, (double)camera->eye[0], (double)camera->eye[1], (double)camera->eye[2],
		(double)camera->target[0], (double)camera->target[1], (double)camera->target[2]);
	launch->checking = true;
	launch->camera = *camera;
	check(what, true);
	return true;
}

// bench.txt beside the title makes a run that isn't a check run a Benchmark, of the seconds it gives.
static bool load_bench(Launch *launch)
{
	uint8_t *text;
	uint32_t bytes;
	const NTSTATUS status = files_read("bench.txt", BENCH_TXT_BYTES, &text, &bytes);
	if (status == STATUS_OBJECT_NAME_NOT_FOUND)
		return true;
	// A check run isn't a Benchmark, so it ignores bench.txt, even one it can't read.
	if (launch->checking) {
		if (NT_SUCCESS(status))
			free(text);
		xsdk_log_write("splat: bench.txt is ignored: a check run isn't a Benchmark");
		return true;
	}
	if (!NT_SUCCESS(status))
		return load_failed(launch, "bench.txt read", files_read_failure(status), status);
	char reason[BENCH_REASON_BYTES];
	const bool parsed = bench_parse(text, bytes, &launch->bench_seconds, reason);
	free(text);
	if (!parsed)
		return load_failed(launch, "bench.txt gives the Benchmark's seconds", reason, CORE_FILE_CORRUPT);
	xsdk_log_write("splat: a Benchmark: %u s round the Start camera's target, in to %.0f%% of its distance and out",
		(unsigned)launch->bench_seconds, (double)(BENCH_CLOSEST_SHARE * 100.0f));
	return true;
}

// Loads what this launch draws. False, with the failure logged as a FAIL, if it can't draw the Scene.
static bool prepare(Launch *launch)
{
	if (!find_scene(launch) || !load_scene(launch) || !load_expected_pixels(launch) || !load_bench(launch))
		return false;
	if (!launch->checking) {
		core_start_camera(launch->scene, &launch->camera);
		xsdk_log_write("splat: %s from the Start camera: planes %.4f to %.1f m, %.2f m/s",
			launch->bench_seconds ? "a Benchmark" : "free flight", (double)launch->camera.near,
			(double)launch->camera.far, (double)launch->scene->speed);
	}
	float constants[CAMERA_CONSTANT_GROUPS * 4];
	if (!camera_constants(&launch->camera, constants))
		return load_failed(launch, "the camera can be drawn from", "it looks straight up or down, or at its own eye",
			STATUS_INVALID_PARAMETER);
	return true;
}

// The failure as the error screen shows it: broken into lines of at most columns cells, at a space where there is one.
static void wrap(const char *text, uint32_t columns, char *lines, size_t bytes)
{
	size_t at = 0;
	while (*text && at + 1 < bytes) {
		size_t length = strlen(text);
		if (length > columns) {
			length = columns;
			while (length > 0 && text[length] != ' ')
				length--;
			if (length == 0)
				length = columns;
		}
		if (at && at + 1 < bytes)
			lines[at++] = '\n';
		for (size_t i = 0; i < length && at + 1 < bytes; i++)
			lines[at++] = text[i];
		text += length;
		while (*text == ' ')
			text++;
	}
	lines[at] = '\0';
}

// The plain error screen: the heading, the failure as its FAIL line gives it, and how to leave. Without text, only its
// background.
static void draw_error_screen(const char *lines, bool text)
{
	xsdk_gpu_set_target(FRAME_WIDTH, FRAME_HEIGHT);
	if (text) {
#ifdef VIEWER_BREAK_HEADING
		// Broken on purpose: the heading in the background's colour, which the error screen's check should see as no
		// text.
		xsdk_text_draw(ERROR_LEFT, ERROR_HEADING_TOP, ERROR_HEADING_SCALE, ERROR_BACKGROUND_ARGB, error_heading);
#else
		xsdk_text_draw(ERROR_LEFT, ERROR_HEADING_TOP, ERROR_HEADING_SCALE, ERROR_TEXT_ARGB, error_heading);
#endif
		xsdk_text_draw(ERROR_LEFT, ERROR_DETAIL_TOP, 1, ERROR_TEXT_ARGB, lines);
		xsdk_text_draw(ERROR_LEFT, ERROR_BACK_TOP, ERROR_BACK_SCALE, ERROR_TEXT_ARGB, error_back);
	}
}

// Seconds since the last call, at most max_step_s; 0 the first time, or if the clock can't be read.
static float frame_step(uint64_t *last_us)
{
	uint64_t now_us;
	if (!perf_now_us(&now_us))
		return 0.0f;
	const float step = *last_us ? (float)(now_us - *last_us) / 1e6f : 0.0f;
	*last_us = now_us;
	return step < max_step_s ? step : max_step_s;
}

// The flight's checks, once Back ends it: pitch never passed its clamp, and the camera never rolled. The pitch check
// only bites if the right stick held pitch at the clamp, which the log's reached figure shows.
static void check_flight(const Flight *flight, float most_lean)
{
	const float reached = flight_degrees(flight->pitch_reached);
	xsdk_log_write("splat: the flight's pitch reached %.3f degrees, its clamp %.0f; the right axis leaned %.2e at most",
		(double)reached, (double)FLIGHT_PITCH_CLAMP_DEGREES, (double)most_lean);
	check("the flight's pitch never passed its clamp", reached <= FLIGHT_PITCH_CLAMP_DEGREES + 0.001f);
	check("the camera never rolled", most_lean <= max_level_error);
}

// What a Benchmark's frames drew: the angle the eye turned about the target, summed frame to frame, and the last
// orbit frame's camera; whether the orbit ran to its end before Back.
typedef struct {
	float turned;
	Camera last;
	bool ended;
} Orbit;

// The Benchmark's checks, once Back ends it: its frames flew the whole orbit, from the angles the drawn cameras turned,
// not from the orbit's own arithmetic, and the camera never rolled.
static void check_orbit(const Orbit *orbit, const Camera *start, float most_lean)
{
	const float whole_turn = 2.0f * 3.14159265f;
	float apart = 0.0f;
	float distance = 0.0f;
	for (int i = 0; i < 3; i++) {
		apart += (orbit->last.eye[i] - start->eye[i]) * (orbit->last.eye[i] - start->eye[i]);
		distance += (start->eye[i] - start->target[i]) * (start->eye[i] - start->target[i]);
	}
	apart = sqrtf(apart / distance);
	xsdk_log_write("splat: the Benchmark's eye turned %.3f degrees about the target and ended %.2e of its distance from "
				   "the Start camera's; the right axis leaned %.2e at most",
		(double)flight_degrees(orbit->turned), (double)apart, (double)most_lean);
	check("the Benchmark flew its whole orbit, back to the Start camera",
		orbit->ended && fabsf(fabsf(orbit->turned) - whole_turn) <= orbit_turn_error * whole_turn &&
			apart <= orbit_end_error);
	check("the camera never rolled", most_lean <= max_level_error);
}

// Adds what a teardown's sorts did to the run's.
static void add_sorts(SortCounts *sorts, SortCounts more)
{
	sorts->sorts += more.sorts;
	sorts->overlapped += more.overlapped;
	sorts->repeated += more.repeated;
	sorts->stuck = sorts->stuck || more.stuck;
}

// Tears the Scene down, twice over, as a swap of Scenes may, and loads it again, adding its sorts to the run's. False,
// with the failure logged as a FAIL and kept for the error screen, if it can't be loaded again.
static bool reload_scene(Launch *launch, SortCounts *sorts)
{
	add_sorts(sorts, core_unload(launch->scene));
	add_sorts(sorts, core_unload(launch->scene));
	xsdk_log_write("splat: %s torn down twice; loading it again", launch->name);
	return load_scene(launch);
}

// Draws the Scene from the flight's camera, or the error screen if it can't be drawn, until Back, with the build's
// label once text is open, and timed if perf isn't NULL. A check run checks frame 1, then tears the Scene down, loads
// it again and checks frame RELOAD_FRAME, and checks again each frame Start returns to its camera. Adds the sorts of
// any Scene it tears down to sorts. Returns whether frame 1 was drawn and, in a check run or on the error screen,
// checked.
static bool draw_until_back(Launch *launch, const Core *core, bool text, Perf *perf, SortCounts *sorts)
{
	static char lines[ERROR_BYTES + ERROR_BYTES / ERROR_COLUMNS + 1];
	wrap(launch->error, ERROR_COLUMNS, lines, sizeof lines);
	char label[LABEL_BYTES];
	snprintf(label, sizeof label, "splat check %s, built %s", build_commit, build_time);
	static Flight flight;
	flight_begin(&flight, &launch->camera, launch->scene->speed);
	// prepare has drawn from this camera already, unless the Scene can't be drawn, when nothing reads the constants.
	float constants[CAMERA_CONSTANT_GROUPS * 4] = { 0 };
	if (!launch->error[0] && !camera_constants(&launch->camera, constants))
		xsdk_log_write("splat: the launch's camera can't be drawn from");
	float most_lean = 0.0f;
	uint64_t last_us = 0;
	bool checked = false;
	// A Benchmark's orbit, timed from its first frame; the camera stays at the orbit's end once it's flown.
	const bool bench = launch->bench_seconds && !launch->error[0];
	Orbit orbit = { .last = launch->camera };
	uint64_t orbit_start_us = 0;
	for (uint32_t frame = 0;; frame++) {
		INPUT_STATE input = { 0 };
		const bool pad_read = XamInputGetState(0, 0, &input) == ERROR_SUCCESS;
		if (pad_read && input.gamepad.buttons & INPUT_GAMEPAD_BACK)
			break;
		const float flown = flight.flown;
		const float turned = flight.turned;
		const float step = frame_step(&last_us);
		// A Benchmark doesn't follow the pad, Back aside.
		const bool returned =
			pad_read && !launch->error[0] && !bench && flight_update(&flight, &input.gamepad, step);
		if (returned)
			xsdk_log_write("splat: Start, after flying %.3f m and turning %.1f degrees", (double)flown,
				(double)flight_degrees(turned));
		Camera camera;
		flight_camera(&flight, &camera);
		// The orbit's last frame is the one that reaches its end; the bench: line follows it.
		bool orbit_ends = false;
		if (bench && !orbit.ended) {
			uint64_t now_us = orbit_start_us;
			if (!perf_now_us(&now_us) && frame == 0)
				now_us = 0;
			if (frame == 0)
				orbit_start_us = now_us;
			const float share = (float)(now_us - orbit_start_us) / (1e6f * (float)launch->bench_seconds);
			orbit_ends = share >= 1.0f;
			bench_orbit(&launch->camera, orbit_ends ? 1.0f : share, &camera);
			orbit.turned += bench_turn(&orbit.last, &camera);
			orbit.last = camera;
		} else if (bench) {
			camera = orbit.last;
		}
		// Pitch stops short of straight up and down, so the camera can always be drawn from; if it couldn't, the last
		// constants stay. constants[1] is the view's right axis's y: 0 while the camera stays level.
		if (!camera_constants(&camera, constants))
			xsdk_log_write(
				"splat: frame %u: the flight's camera can't be drawn from; the last one stays", (unsigned)frame);
		else if (fabsf(constants[1]) > most_lean)
			most_lean = fabsf(constants[1]);
		// The frame after a check run's first: the Scene drawn again after its teardown should match the same pixels.
		bool reloaded = false;
		if (launch->checking && !launch->error[0] && frame == RELOAD_FRAME) {
			reloaded = reload_scene(launch, sorts);
			if (!reloaded)
				wrap(launch->error, ERROR_COLUMNS, lines, sizeof lines);
		}
		uint32_t address;
		const NTSTATUS status = xsdk_present_begin(&address, BEGIN_TIMEOUT_MS);
		if (!NT_SUCCESS(status)) {
			xsdk_log_write("splat: xsdk_present_begin failed: 0x%08X", (unsigned)status);
			break;
		}
		if (perf)
			perf_frame_start(perf, frame);
		// Frame 0's background is whatever eDRAM held, so the checks look at frame 1 and later.
		const bool check_now =
			frame >= 1 && launch->checking && !launch->error[0] && (frame == 1 || returned || reloaded);
		if (launch->error[0]) {
			draw_error_screen(lines, text);
		} else {
			// A frame the checks look at is drawn in its own camera's order; others may draw the last order done.
			SortTaken taken;
			const uint32_t splats = core_draw(core, launch->scene, &camera, constants, check_now, &taken);
			if (taken.taken && perf)
				perf_sorted(perf, taken.sort_us, taken.copy_us);
			if (perf)
				perf_drawn(perf, splats);
			if (check_now)
				xsdk_log_write("splat: frame %u: %u of %u Splats visible", (unsigned)frame, (unsigned)splats,
					(unsigned)launch->scene->splat_count);
		}
		// Not on a frame the checks look at, so that it never covers a pixel they read.
		if (text && frame >= LABEL_FIRST_FRAME && !check_now)
			xsdk_text_draw(LABEL_LEFT, LABEL_TOP, 1, LABEL_ARGB, label);
		// Copies the frame into the front buffer, then clears eDRAM to the background for the next one.
		xsdk_gpu_resolve(address, FRAME_WIDTH, FRAME_HEIGHT,
			launch->error[0] ? ERROR_BACKGROUND_ARGB : launch->scene->background_argb);
		if (perf)
			perf_frame_end(perf, frame);
		if (orbit_ends) {
			orbit.ended = true;
			if (perf)
				perf_bench_end(perf);
		}
		if (frame == 1 && launch->error[0])
			checked = check_error_screen(address);
		else if (check_now && frame == 1)
			checked = check_frame(launch, address, "");
		else if (check_now)
			check_frame(launch, address, returned ? "after Start, " : "after loading again, ");
		xsdk_present_end();
	}
	if (bench)
		check_orbit(&orbit, &launch->camera, most_lean);
	else if (!launch->error[0])
		check_flight(&flight, most_lean);
	return checked;
}

int main(void)
{
	xsdk_log_write("splat: splat check %s, built %s", build_commit, build_time);
	xsdk_log_write("splat: the Scene beside the title; press Back to end");
	const NTSTATUS splash = xsdk_splash_show(SPLASH_MS);
	if (!NT_SUCCESS(splash))
		xsdk_log_write("splat: xsdk_splash_show failed: 0x%08X", (unsigned)splash);
	NTSTATUS status = xsdk_gpu_open();
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: xsdk_gpu_open failed: 0x%08X", (unsigned)status);
		return finish(1);
	}
	static Core core;
	status = core_open(&core);
	if (!NT_SUCCESS(status))
		return finish(1);
	// Big: the camera's constants and the Scene's state stay off the stack.
	static Launch launch;
	static CoreScene scene;
	launch.scene = &scene;
	// A Scene that can't be drawn shows the error screen until Back.
	const bool drawable = prepare(&launch);
	// Text draws the build's label, and the error screen. Without it the Scene is still drawn, unlabelled.
	status = xsdk_text_open();
	const bool text = NT_SUCCESS(status);
	if (!text)
		xsdk_log_write("splat: xsdk_text_open failed: 0x%08X", (unsigned)status);
	// Free flight and a Benchmark are timed; a check run or the error screen isn't. A Benchmark keeps room for every
	// frame of its orbit.
	static Perf perf;
	bool timed = false;
	if (drawable && !launch.checking) {
		const uint32_t bench_frames = launch.bench_seconds ? (launch.bench_seconds + 1) * REFRESH_HZ : 0;
		timed = NT_SUCCESS(perf_open(&perf, scene.splat_count, bench_frames));
		if (timed && bench_frames)
			xsdk_log_write("splat: a Benchmark, one bench: line at its end");
		else if (bench_frames)
			check("a Benchmark's frames were timed, for its bench: line", false);
		else if (timed)
			xsdk_log_write("splat: free flight, a perf: line every %u s", (unsigned)PERF_PERIOD_S);
	}
	uint32_t width = 0;
	uint32_t height = 0;
	status = xsdk_present_open(XSDK_DISPLAY_720P, BUFFERS, SWAP_INTERVAL, &width, &height);
	if (!NT_SUCCESS(status)) {
		// The title's exit frees GPU memory and gives the GPU back.
		xsdk_log_write("splat: xsdk_present_open failed: 0x%08X", (unsigned)status);
		return finish(1);
	}
	bool checked = false;
	SortCounts sorts = { 0 };
	if (width == FRAME_WIDTH && height == FRAME_HEIGHT)
		checked = draw_until_back(&launch, &core, text, timed ? &perf : NULL, &sorts);
	else
		xsdk_log_write("splat: the display gave %ux%u, not %ux%u", (unsigned)width, (unsigned)height,
			(unsigned)FRAME_WIDTH, (unsigned)FRAME_HEIGHT);
	// A check run or an error screen that ends before its checks have looked at a frame has proved nothing.
	if ((launch.checking || !drawable) && !checked)
		check("a frame was drawn and checked", false);
	// The GPU finishes with the Scene's buffers and the workers stop before the memory they read and write is freed.
	add_sorts(&sorts, core_unload(&scene));
	xsdk_present_close();
	if (drawable) {
		xsdk_log_write("splat: %u sorts, %u of them over a buffer a queued draw might read, %u for a camera already "
					   "sorted for",
			(unsigned)sorts.sorts, (unsigned)sorts.overlapped, (unsigned)sorts.repeated);
		check("no instance buffer was rewritten while a queued draw might read it", sorts.overlapped == 0);
		check("no sort ran for a camera already sorted for, as a still camera would cause", sorts.repeated == 0);
		check("every teardown stopped the sort's workers", !sorts.stuck);
	}
	if (timed)
		perf_close(&perf);
	if (text)
		xsdk_text_close();
	free(launch.pixels_data);
	core_close(&core);
	status = xsdk_gpu_close();
	if (!NT_SUCCESS(status))
		xsdk_log_write("splat: xsdk_gpu_close failed: 0x%08X", (unsigned)status);
	xsdk_log_write("splat: done");
	return finish(drawable ? 0 : 1);
}

// The checks: what the title can tell of itself from the log, as it can't see the screen.

static uint32_t passed_count;
static uint32_t failed_count;

static void check(const char *name, bool passed)
{
	xsdk_log_write("%s: %s", passed ? "PASS" : "FAIL", name);
	passed_count += passed;
	failed_count += !passed;
}

// Logs the checks' tally and gives main's status: 1 if anything failed.
static int finish(int status)
{
	xsdk_log_write("checks: %u passed, %u failed", (unsigned)passed_count, (unsigned)failed_count);
	return status != 0 || failed_count != 0;
}

// The frame the GPU has been asked to resolve to address, once it has, as a texture to download rows of. False, with
// the failed call logged, if it can't be read.
static bool open_frame(uint32_t address, XsdkTexture *frame)
{
	NTSTATUS status = xsdk_gpu_wait(xsdk_gpu_fence(), FENCE_TIMEOUT_MS);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: xsdk_gpu_wait failed: 0x%08X", (unsigned)status);
		return false;
	}
	// The frame lies in memory as a tiled texture does, so a download untiles it.
	status = xsdk_texture_init(frame, XSDK_FORMAT_A8R8G8B8, FRAME_WIDTH, FRAME_HEIGHT, 1, true);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: xsdk_texture_init failed: 0x%08X", (unsigned)status);
		return false;
	}
	xsdk_texture_attach(frame, xsdk_present_pixels(address));
	return true;
}

// A downloaded pixel as 0xRRGGBB: each holds its bytes B, G, R, then A (xsdk docs/HARDWARE.md, "A title's buffer on
// screen").
static uint32_t frame_rgb(uint32_t pixel)
{
	return __builtin_bswap32(pixel) & 0xFFFFFF;
}

// Checks the error screen the GPU has been asked to resolve to address: its background where nothing is drawn, and its
// heading's text across the row through the heading's middle. Returns whether it could look.
static bool check_error_screen(uint32_t address)
{
	XsdkTexture frame;
	if (!open_frame(address, &frame))
		return false;
	static uint32_t row[FRAME_WIDTH];
	const uint32_t y = ERROR_HEADING_TOP + XSDK_TEXT_CELL_HEIGHT * ERROR_HEADING_SCALE / 2;
	xsdk_texture_download_rows(&frame, 0, y, 1, row, sizeof row);
	const uint32_t background = frame_rgb(row[0]);
	uint32_t text_pixels = 0;
	for (uint32_t x = 0; x < FRAME_WIDTH; x++)
		text_pixels += frame_rgb(row[x]) == (ERROR_TEXT_ARGB & 0xFFFFFF);
	const bool passed = background == (ERROR_BACKGROUND_ARGB & 0xFFFFFF) && text_pixels > 0;
	if (!passed)
		xsdk_log_write("splat: the error screen's row %u held %06X at its left edge, expected %06X, and %u pixels of "
					   "text",
			(unsigned)y, (unsigned)background, (unsigned)(ERROR_BACKGROUND_ARGB & 0xFFFFFF), (unsigned)text_pixels);
	check("the error screen was drawn", passed);
	return true;
}

static bool within_tolerance(uint32_t actual, uint32_t expected, uint32_t tolerance)
{
	for (uint32_t shift = 0; shift <= 16; shift += 8) {
		const int difference = (int)(actual >> shift & 0xFF) - (int)(expected >> shift & 0xFF);
		if (difference > (int)tolerance || difference < -(int)tolerance)
			return false;
	}
	return true;
}

// Checks each expected pixel of a frame the GPU has been asked to resolve to address, each check's name led by when.
// Returns whether it could look.
static bool check_frame(const Launch *launch, uint32_t address, const char *when)
{
	XsdkTexture frame;
	if (!open_frame(address, &frame))
		return false;
	const ExpectedPixels *const pixels = &launch->expected;
	for (uint32_t i = 0; i < pixels->pixel_count; i++) {
		const ExpectedPixel expected = pixels_at(pixels, i);
		static uint32_t row[FRAME_WIDTH];
		xsdk_texture_download_rows(&frame, 0, expected.y, 1, row, sizeof row);
		const uint32_t actual = frame_rgb(row[expected.x]);
		const bool passed = within_tolerance(actual, expected.rgb, pixels->tolerance);
		if (!passed)
			xsdk_log_write("splat: pixel (%u, %u) held %06X, expected %06X within %u", (unsigned)expected.x,
				(unsigned)expected.y, (unsigned)actual, (unsigned)expected.rgb, (unsigned)pixels->tolerance);
		char name[FILES_NAME_BYTES + 64];
		snprintf(name, sizeof name, "%s%s: pixel (%u, %u) is %06X", when, launch->name, (unsigned)expected.x,
			(unsigned)expected.y, (unsigned)expected.rgb);
		check(name, passed);
	}
	return true;
}
