// splat: the Gaussian splat viewer. It loads the Scene named by scene.txt, or else the only .xsplat beside it, and
// draws its Splats as instanced quads, blended back to front with premultiplied alpha over the Scene's background. With
// an expected-pixels file beside the Scene file (the Scene file's name with .pixels for .xsplat) it draws from that
// file's camera and checks its pixels. Otherwise, with bench.txt beside it, it runs a Benchmark: a fixed orbit from
// the Start camera, timed, ending in one bench: line (bench.h); and without, the pad flies the camera from the Start
// camera. It runs until Back, or until the title is left through the Guide's Xbox Home.
//
// A Scene that can't be found, read or drawn logs one FAIL line with the reason and status, and shows a plain error
// screen saying so until Back; the title checks that screen's pixels as it checks a Scene's.
//
// A worker thread sorts the Splats back to front into one of two instance buffers whenever the camera turns, and the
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
#include "files.h"
#include "flight.h"
#include "perf.h"
#include "pixels.h"
#include "scene.h"
#include "sort.h"
#include "splat_experiment_shaders.h"
#include "xsdk/gpu.h"
#include "xsdk/kernel.h"
#include "xsdk/log.h"
#include "xsdk/present.h"
#include "xsdk/shader.h"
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
	FRAME_WIDTH = 1280,
	FRAME_HEIGHT = 720,
	// A quad of two triangles over four corners, each -1 or 1 along the Splat's major and minor axes, at the vertex's
	// rate; drawn from repeated indices, so that the GPU shades each corner once, not once a triangle.
	CORNERS = 4,
	QUAD_INDICES = 6,
	CORNER_BYTES = 8,
	CORNERS_BYTES = CORNERS * CORNER_BYTES,
	// The two instance buffers follow the corners in the same block of GPU memory, each starting on 256 bytes: a stream
	// starts on 4 bytes, and the sort's vector stores need 16.
	RECORDS_OFFSET = 256,
	BUFFER_ALIGN = 256,
	SCENE_TXT_BYTES = 1024,
	BENCH_TXT_BYTES = 1024,
	// The display's refresh, frames a second: a Benchmark keeps room for this many frames a second of its orbit, and
	// a second over.
	REFRESH_HZ = 60,
	MAX_TOLERANCE = 255,
	// A load failure as its FAIL line names it: what failed, the reason and the status.
	ERROR_BYTES = FILES_NAME_BYTES + SCENE_REASON_BYTES + 64,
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
};

// The status of a file the title read but can't use, as its contents don't match their format: NT's
// file_corrupt_status (Wine, include/ntstatus.h), which xsdk's kernel.h doesn't name.
static const NTSTATUS file_corrupt_status = (NTSTATUS)0xC0000102;

static const char error_heading[] = "The Scene can't be shown";
static const char error_back[] = "Press Back to quit.";

// Free flight's field of view, degrees vertical, as the Reference renderer's (converter/FORMAT.md). Its near and far
// planes and its speed come from the Scene's size (scene_reach).
static const float fov_y = 60.0f;
// Near is this share of the Scene's reach and far this many times it; at full stick the flight crosses the reach in
// this many seconds.
static const float near_share = 1e-2f;
static const float far_multiple = 4.0f;
static const float crossing_seconds = 8.0f;
// A frame's time step is capped, so that a stall doesn't throw the camera far.
static const float max_step_s = 0.1f;
// The camera's right axis may lean this far from level before it counts as a roll (float rounding is far below it).
static const float max_level_error = 1e-5f;
// A Benchmark's eye must turn a whole turn about the target, and end this close to the Start camera's eye, as a share
// of its distance from the target.
static const float orbit_turn_error = 1e-3f;
static const float orbit_end_error = 1e-3f;

// The vertex shader's inputs (splat.vert). Each element goes to the input whose location has its usage: 0 POSITION,
// 1 COLOR, 2 TEXCOORD, 3 TEXCOORD1, 4 TEXCOORD2 (xenos-toolchain/docs/xsc.md, "Interface conventions"). The corner is
// at the vertex's rate, in stream 0; the Draw record at the instance's, in stream 1.
static const XsdkVertexElement layout[] = {
	{ .usage = XSDK_USAGE_POSITION, .format = XSDK_VERTEX_FLOAT2, .stream = 0 },
	{ .usage = XSDK_USAGE_COLOR,
		.format = XSDK_VERTEX_UBYTE4N,
		.stream = 1,
		.offset_bytes = DRAW_COLOUR_OFFSET,
		.per_instance = true },
	{ .usage = XSDK_USAGE_TEXCOORD,
		.format = XSDK_VERTEX_FLOAT3,
		.stream = 1,
		.offset_bytes = DRAW_POSITION_OFFSET,
		.per_instance = true },
	{ .usage = XSDK_USAGE_TEXCOORD,
		.usage_index = 1,
		.format = XSDK_VERTEX_HALF4,
		.stream = 1,
		.offset_bytes = DRAW_SCALE_OFFSET,
		.per_instance = true },
	{ .usage = XSDK_USAGE_TEXCOORD,
		.usage_index = 2,
		.format = XSDK_VERTEX_SHORT4N,
		.stream = 1,
		.offset_bytes = DRAW_ROTATION_OFFSET,
		.per_instance = true },
};
static const uint32_t strides[] = { CORNER_BYTES, DRAW_RECORD_BYTES };

// What this launch draws: the Scene, the camera, and the pixels to check if this is a check launch.
typedef struct {
	char name[FILES_NAME_BYTES];
	uint8_t *scene_data;
	Scene scene;
	uint8_t *pixels_data;
	ExpectedPixels expected;
	bool checking;
	// A Benchmark's seconds, from bench.txt; 0 for none.
	uint32_t bench_seconds;
	// The camera the launch opens at: the Start camera, or a check run's.
	Camera camera;
	// Free flight's speed at full stick, metres a second.
	float speed;
	uint32_t background_argb;
	// The Draw records in the Scene file's order, 16-byte aligned, for the sort to copy from.
	uint32_t *records;
	// The corners, then the two instance buffers the sort fills, in one block of GPU memory.
	volatile uint32_t *memory;
	volatile uint32_t *buffers[SORT_BUFFERS];
	// The quad's indices, repeated for as many Splats as one draw packet takes (xsdk gpu.h).
	volatile uint32_t *indices;
	XsdkRepeatedIndices quad_indices;
	uint32_t splat_count;
	// The Chunks' boxes, which the drawing thread culls each frame.
	ChunkBox *boxes;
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

// Why files_read returned status, in words; the call that failed has logged its own line.
static const char *read_failure(NTSTATUS status)
{
	if (status == STATUS_OBJECT_NAME_NOT_FOUND)
		return "it isn't there";
	if (status == STATUS_INSUFFICIENT_RESOURCES)
		return "it's larger than the title takes";
	return "it can't be read";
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
		return load_failed(launch, "scene.txt read", read_failure(status), status);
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

static bool load_scene(Launch *launch)
{
	if (!find_scene(launch))
		return false;
	char what[FILES_NAME_BYTES + 16];
	snprintf(what, sizeof what, "%s loaded", launch->name);
	uint32_t bytes;
	const NTSTATUS status = files_read(launch->name, SCENE_MAX_BYTES, &launch->scene_data, &bytes);
	if (!NT_SUCCESS(status))
		return load_failed(launch, what, read_failure(status), status);
	char reason[SCENE_REASON_BYTES];
	if (!scene_parse(launch->scene_data, bytes, &launch->scene, reason))
		return load_failed(launch, what, reason, file_corrupt_status);
	xsdk_log_write("splat: %s: %u Splats in %u Chunks", launch->name, (unsigned)launch->scene.splat_count,
		(unsigned)launch->scene.chunk_count);
	check(what, true);
	return true;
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
		return load_failed(launch, what, read_failure(status), status);
	char reason[PIXELS_REASON_BYTES];
	if (!pixels_parse(launch->pixels_data, bytes, &launch->expected, reason))
		return load_failed(launch, what, reason, file_corrupt_status);
	const ExpectedPixels *const expected = &launch->expected;
	const Camera *const camera = &expected->camera;
	if (camera->width != FRAME_WIDTH || camera->height != FRAME_HEIGHT || expected->tolerance > MAX_TOLERANCE) {
		snprintf(reason, sizeof reason, "a %ux%u frame within %u, where the title draws %ux%u",
			(unsigned)camera->width, (unsigned)camera->height, (unsigned)expected->tolerance, (unsigned)FRAME_WIDTH,
			(unsigned)FRAME_HEIGHT);
		return load_failed(launch, what, reason, file_corrupt_status);
	}
	for (uint32_t i = 0; i < expected->pixel_count; i++) {
		const ExpectedPixel pixel = pixels_at(expected, i);
		if (pixel.x >= FRAME_WIDTH || pixel.y >= FRAME_HEIGHT) {
			snprintf(reason, sizeof reason, "pixel %u at (%u, %u) is outside the frame", (unsigned)i,
				(unsigned)pixel.x, (unsigned)pixel.y);
			return load_failed(launch, what, reason, file_corrupt_status);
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
		return load_failed(launch, "bench.txt read", read_failure(status), status);
	char reason[BENCH_REASON_BYTES];
	const bool parsed = bench_parse(text, bytes, &launch->bench_seconds, reason);
	free(text);
	if (!parsed)
		return load_failed(launch, "bench.txt gives the Benchmark's seconds", reason, file_corrupt_status);
	xsdk_log_write("splat: a Benchmark: %u s round the Start camera's target, in to %.0f%% of its distance and out",
		(unsigned)launch->bench_seconds, (double)(BENCH_CLOSEST_SHARE * 100.0f));
	return true;
}

// The Draw records into CPU memory, in the Scene file's order, and the corners into GPU memory, which takes volatile
// 32-bit stores (xsdk docs/PITFALLS.md), with room after them for the two instance buffers; then the sort's worker.
static bool upload(Launch *launch, Sorter *sorter)
{
	const uint32_t splat_count = launch->scene.splat_count;
	// At least one record, so that an empty Scene's records aren't NULL; aligned_alloc takes a multiple of 16 bytes.
	const uint32_t records_bytes = (splat_count ? splat_count : 1) * DRAW_RECORD_BYTES;
	launch->records = aligned_alloc(16, records_bytes);
	if (!launch->records) {
		char reason[64];
		snprintf(reason, sizeof reason, "aligned_alloc of %u bytes failed", (unsigned)records_bytes);
		return load_failed(launch, "the Draw records made", reason, STATUS_NO_MEMORY);
	}
	for (uint32_t s = 0; s < splat_count; s++)
		scene_draw_record(&launch->scene, s, launch->records + s * DRAW_RECORD_WORDS);
	const uint32_t buffer_bytes = (records_bytes + BUFFER_ALIGN - 1) / BUFFER_ALIGN * BUFFER_ALIGN;
	const uint32_t bytes = RECORDS_OFFSET + SORT_BUFFERS * buffer_bytes;
	launch->memory = xsdk_gpu_alloc(bytes);
	if (!launch->memory) {
		char reason[64];
		snprintf(reason, sizeof reason, "xsdk_gpu_alloc of %u bytes failed", (unsigned)bytes);
		return load_failed(launch, "the instance buffers made", reason, STATUS_NO_MEMORY);
	}
	static const float corners[CORNERS][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
	uint32_t words[CORNERS_BYTES / 4];
	memcpy(words, corners, sizeof corners);
	for (uint32_t i = 0; i < CORNERS_BYTES / 4; i++)
		launch->memory[i] = words[i];
	xsdk_gpu_invalidate(xsdk_gpu_address(launch->memory), CORNERS_BYTES);
	static const uint32_t quad[QUAD_INDICES] = { 0, 1, 2, 0, 2, 3 };
	const uint32_t index_bytes = xsdk_gpu_repeated_index_bytes(quad, QUAD_INDICES, 0);
	launch->indices = xsdk_gpu_alloc(index_bytes);
	if (!launch->indices) {
		char reason[64];
		snprintf(reason, sizeof reason, "xsdk_gpu_alloc of %u bytes failed", (unsigned)index_bytes);
		return load_failed(launch, "the quads' indices made", reason, STATUS_NO_MEMORY);
	}
	xsdk_gpu_repeat_indices(&launch->quad_indices, launch->indices, quad, QUAD_INDICES, 0);
	xsdk_gpu_invalidate(xsdk_gpu_address(launch->indices), index_bytes);
	for (uint32_t b = 0; b < SORT_BUFFERS; b++)
		launch->buffers[b] = launch->memory + (RECORDS_OFFSET + b * buffer_bytes) / 4;
	launch->splat_count = splat_count;
	const uint32_t chunk_count = launch->scene.chunk_count;
	launch->boxes = malloc((chunk_count ? chunk_count : 1) * sizeof *launch->boxes);
	if (!launch->boxes) {
		char reason[64];
		snprintf(reason, sizeof reason, "malloc of boxes for %u Chunks failed", (unsigned)chunk_count);
		return load_failed(launch, "the Chunks' boxes made", reason, STATUS_NO_MEMORY);
	}
	for (uint32_t c = 0; c < chunk_count; c++)
		scene_chunk_box(&launch->scene, c, launch->boxes[c].min, launch->boxes[c].max);
	const NTSTATUS status = sorter_open(sorter, launch->records, splat_count, launch->boxes, chunk_count,
		launch->scene.chunk_size, launch->buffers);
	if (!NT_SUCCESS(status))
		return load_failed(launch, "the sort started", "its worker or scratch couldn't be had", status);
	return true;
}

// Loads what this launch draws. False, with the failure logged as a FAIL, if it can't draw the Scene.
static bool prepare(Launch *launch, Sorter *sorter)
{
	if (!load_scene(launch) || !load_expected_pixels(launch) || !load_bench(launch))
		return false;
	const Scene *const scene = &launch->scene;
	launch->background_argb =
		0xFF000000u | (uint32_t)scene->background[0] << 16 | (uint32_t)scene->background[1] << 8 | scene->background[2];
	const float reach = scene_reach(scene);
	launch->speed = reach / crossing_seconds;
	if (!launch->checking) {
		launch->camera = (Camera){ .fov_y = fov_y, .near = reach * near_share, .far = reach * far_multiple,
			.width = FRAME_WIDTH, .height = FRAME_HEIGHT };
		memcpy(launch->camera.eye, scene->start_position, sizeof launch->camera.eye);
		memcpy(launch->camera.target, scene->start_target, sizeof launch->camera.target);
		xsdk_log_write("splat: %s from the Start camera: planes %.4f to %.1f m, %.2f m/s",
			launch->bench_seconds ? "a Benchmark" : "free flight", (double)launch->camera.near,
			(double)launch->camera.far, (double)launch->speed);
	}
	float constants[CAMERA_CONSTANT_GROUPS * 4];
	if (!camera_constants(&launch->camera, constants))
		return load_failed(launch, "the camera can be drawn from", "it looks straight up or down, or at its own eye",
			STATUS_INVALID_PARAMETER);
	return upload(launch, sorter);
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

// Draws the splats Splats in the instance buffer the sort last filled, then fences the draw. Returns the fence, which
// tells the sort when the GPU has finished reading that buffer; 0 if nothing was drawn.
static uint32_t draw(const Launch *launch, int32_t buffer, uint32_t splats, const float *constants,
	const XsdkShader *vertex, const XsdkShader *pixel, const XsdkBlendState *blend)
{
	// The target and the resolve both undo blending and the shaders, so they are set again each frame.
	xsdk_gpu_set_target(FRAME_WIDTH, FRAME_HEIGHT);
	if (splats && buffer >= 0) {
		xsdk_gpu_set_shaders(vertex, pixel);
		xsdk_built_shader_set_literals(&splat_vert);
		xsdk_built_shader_set_literals(&splat_frag);
		xsdk_gpu_set_vertex_constants(SPLAT_VERT_PUSH, constants, SPLAT_VERT_PUSH_REGISTERS);
		xsdk_gpu_set_blend(blend);
		xsdk_gpu_set_vertices(0, xsdk_gpu_address(launch->memory), CORNERS_BYTES);
		xsdk_gpu_set_vertices(
			1, xsdk_gpu_address(launch->buffers[buffer]), splats * DRAW_RECORD_BYTES);
		xsdk_gpu_draw_indexed_instanced(XSDK_PRIMITIVE_TRIANGLE_LIST, &launch->quad_indices, 0, splats);
		return xsdk_gpu_fence();
	}
	return 0;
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

// Draws the Scene from the flight's camera, or the error screen if it can't be drawn, until Back, with the build's
// label once text is open, and timed if perf isn't NULL. A check run checks frame 1, and again each frame Start returns
// to its camera. Returns whether frame 1 was drawn and, in a check run or on the error screen, checked.
static bool draw_until_back(const Launch *launch, Sorter *sorter, const XsdkShader *vertex, const XsdkShader *pixel,
	const XsdkBlendState *blend, bool text, Perf *perf)
{
	static char lines[ERROR_BYTES + ERROR_BYTES / ERROR_COLUMNS + 1];
	wrap(launch->error, ERROR_COLUMNS, lines, sizeof lines);
	char label[LABEL_BYTES];
	snprintf(label, sizeof label, "splat experiment %s, built %s", build_commit, build_time);
	static Flight flight;
	flight_begin(&flight, &launch->camera, launch->speed);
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
		uint32_t address;
		const NTSTATUS status = xsdk_present_begin(&address, BEGIN_TIMEOUT_MS);
		if (!NT_SUCCESS(status)) {
			xsdk_log_write("splat: xsdk_present_begin failed: 0x%08X", (unsigned)status);
			break;
		}
		if (perf)
			perf_frame_start(perf, frame);
		// Frame 0's background is whatever eDRAM held, so the checks look at frame 1 and later.
		const bool check_now = frame >= 1 && launch->checking && (frame == 1 || returned);
		if (launch->error[0]) {
			draw_error_screen(lines, text);
		} else {
			// A frame the checks look at is drawn in its own camera's order; others may draw the last order done.
			SortTaken taken;
			uint32_t splats;
			const int32_t buffer = sorter_frame(sorter, &camera, check_now, &splats, &taken);
			if (taken.taken && perf)
				perf_sorted(perf, taken.sort_us, taken.copy_us);
			if (perf)
				perf_drawn(perf, splats);
			if (check_now)
				xsdk_log_write("splat: frame %u: %u of %u Splats visible", (unsigned)frame, (unsigned)splats,
					(unsigned)launch->splat_count);
			const uint32_t fence = draw(launch, buffer, splats, constants, vertex, pixel, blend);
			if (fence)
				sorter_drawn(sorter, fence);
		}
		// Not on a frame the checks look at, so that it never covers a pixel they read.
		if (text && frame >= LABEL_FIRST_FRAME && !check_now)
			xsdk_text_draw(LABEL_LEFT, LABEL_TOP, 1, LABEL_ARGB, label);
		// Copies the frame into the front buffer, then clears eDRAM to the background for the next one.
		xsdk_gpu_resolve(address, FRAME_WIDTH, FRAME_HEIGHT,
			launch->error[0] ? ERROR_BACKGROUND_ARGB : launch->background_argb);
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
			check_frame(launch, address, "after Start, ");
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
	xsdk_log_write("splat: splat experiment %s, built %s", build_commit, build_time);
	xsdk_log_write("splat: the Scene beside the title; press Back to end");
	const NTSTATUS splash = xsdk_splash_show(SPLASH_MS);
	if (!NT_SUCCESS(splash))
		xsdk_log_write("splat: xsdk_splash_show failed: 0x%08X", (unsigned)splash);
	NTSTATUS status = xsdk_gpu_open();
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: xsdk_gpu_open failed: 0x%08X", (unsigned)status);
		return finish(1);
	}
	XsdkShader vertex = { .microcode = NULL };
	XsdkShader pixel = { .microcode = NULL };
	status = xsdk_shader_load(&vertex, splat_vert.container, splat_vert.container_bytes);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: xsdk_shader_load(splat.vert) failed: 0x%08X", (unsigned)status);
		return finish(1);
	}
	status = xsdk_shader_load(&pixel, splat_frag.container, splat_frag.container_bytes);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: xsdk_shader_load(splat.frag) failed: 0x%08X", (unsigned)status);
		return finish(1);
	}
	status = xsdk_shader_set_vertex_layout(&vertex, layout, sizeof layout / sizeof layout[0], strides);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: xsdk_shader_set_vertex_layout failed: 0x%08X", (unsigned)status);
		return finish(1);
	}
	// Back to front, premultiplied: the frame becomes colour * alpha + frame * (1 - alpha).
	XsdkBlendState blend;
	xsdk_gpu_blend_state(&blend,
		&(XsdkBlend){
			.color_source = XSDK_BLEND_ONE,
			.color_dest = XSDK_BLEND_ONE_MINUS_SRC_ALPHA,
			.color_op = XSDK_BLEND_OP_ADD,
			.alpha_source = XSDK_BLEND_ONE,
			.alpha_dest = XSDK_BLEND_ONE_MINUS_SRC_ALPHA,
			.alpha_op = XSDK_BLEND_OP_ADD,
			.write_mask = XSDK_WRITE_ALL,
		});
	// Big: the camera's constants and the Scene's state stay off the stack.
	static Launch launch;
	static Sorter sorter;
	launch.background_argb = 0xFF000000u;
	// A Scene that can't be drawn shows the error screen until Back.
	const bool drawable = prepare(&launch, &sorter);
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
		timed = NT_SUCCESS(perf_open(&perf, launch.splat_count, bench_frames));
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
	if (width == FRAME_WIDTH && height == FRAME_HEIGHT)
		checked = draw_until_back(&launch, &sorter, &vertex, &pixel, &blend, text, timed ? &perf : NULL);
	else
		xsdk_log_write("splat: the display gave %ux%u, not %ux%u", (unsigned)width, (unsigned)height,
			(unsigned)FRAME_WIDTH, (unsigned)FRAME_HEIGHT);
	// A check run or an error screen that ends before its checks have looked at a frame has proved nothing.
	if ((launch.checking || !drawable) && !checked)
		check("a frame was drawn and checked", false);
	xsdk_present_close();
	// The worker stops before the memory it reads and writes is freed.
	const SortCounts sorts = sorter_close(&sorter);
	if (drawable) {
		xsdk_log_write("splat: %u sorts, %u of them over a buffer a queued draw might read, %u for a camera already "
					   "sorted for",
			(unsigned)sorts.sorts, (unsigned)sorts.overlapped, (unsigned)sorts.repeated);
		check("no instance buffer was rewritten while a queued draw might read it", sorts.overlapped == 0);
		check("no sort ran for a camera already sorted for, as a still camera would cause", sorts.repeated == 0);
	}
	if (timed)
		perf_close(&perf);
	if (text)
		xsdk_text_close();
	if (launch.memory)
		xsdk_gpu_free(launch.memory);
	if (launch.indices)
		xsdk_gpu_free(launch.indices);
	free(launch.records);
	free(launch.boxes);
	free(launch.pixels_data);
	free(launch.scene_data);
	xsdk_shader_free(&pixel);
	xsdk_shader_free(&vertex);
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
