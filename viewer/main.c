// splat: the Gaussian splat viewer. It loads the Scene named by scene.txt, or else the only .xsplat beside it, and
// draws its Splats as instanced quads, blended back to front with premultiplied alpha over the Scene's background. With
// an expected-pixels file beside the Scene file (the Scene file's name with .pixels for .xsplat) it draws from that
// file's camera and checks its pixels; otherwise it draws from the Start camera. It runs until Back, or until the title
// is left through the Guide's Xbox Home.
//
// For now the Splats are drawn in the Scene file's order; sorting them back to front is ticket 09's.

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "camera.h"
#include "files.h"
#include "pixels.h"
#include "scene.h"
#include "splat_shaders.h"
#include "xsdk/gpu.h"
#include "xsdk/kernel.h"
#include "xsdk/log.h"
#include "xsdk/present.h"
#include "xsdk/shader.h"
#include "xsdk/splash.h"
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
	// A quad of two triangles, its corners -1 or 1 along the Splat's major and minor axes, at the vertex's rate.
	CORNERS = 6,
	CORNER_BYTES = 8,
	CORNERS_BYTES = CORNERS * CORNER_BYTES,
	// The Draw records follow the corners in the same block of GPU memory, a stream starting on 4 bytes.
	RECORDS_OFFSET = 256,
	SCENE_TXT_BYTES = 1024,
	MAX_TOLERANCE = 255,
};

// Until ticket 08 works them out from the Scene's bounds: the Reference renderer's defaults (converter/FORMAT.md).
static const float default_fov_y = 60.0f;
static const float default_near = 0.01f;
static const float default_far = 1000.0f;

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
	Camera camera;
	uint32_t background_argb;
	// The camera as splat.vert's constants take it.
	float constants[CAMERA_CONSTANT_GROUPS * 4];
	// The corners, then the Draw records, in one block of GPU memory.
	volatile uint32_t *memory;
	uint32_t splat_count;
} Launch;

// The checks, below main.
static bool check_frame(const Launch *launch, uint32_t address);
static void check(const char *name, bool passed);
static int finish(int status);

// Logs the check that a file loaded, named for the file.
static bool loaded(const char *file, bool passed)
{
	char name[FILES_NAME_BYTES + 16];
	snprintf(name, sizeof name, "%s loaded", file);
	check(name, passed);
	return passed;
}

// The Scene file's name: scene.txt's first line, or else the only .xsplat beside the title.
static bool find_scene(char name[FILES_NAME_BYTES])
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
			memcpy(name, text, length);
			name[length] = '\0';
			xsdk_log_write("splat: scene.txt names %s", name);
		} else {
			xsdk_log_write("splat: scene.txt's first line isn't a relative path under %u bytes",
				(unsigned)FILES_NAME_BYTES);
		}
		free(text);
		check("scene.txt names a Scene file", relative);
		return relative;
	}
	if (status != STATUS_OBJECT_NAME_NOT_FOUND) {
		check("scene.txt read", false);
		return false;
	}
	status = files_find_only(".xsplat", name);
	if (NT_SUCCESS(status)) {
		xsdk_log_write("splat: no scene.txt; %s is the only .xsplat", name);
		return true;
	}
	if (status == STATUS_OBJECT_NAME_NOT_FOUND)
		xsdk_log_write("splat: no scene.txt and no .xsplat beside the title");
	else if (status == STATUS_OBJECT_NAME_COLLISION)
		xsdk_log_write("splat: no scene.txt, and more than one .xsplat beside the title");
	check("a Scene file was found", false);
	return false;
}

static bool load_scene(Launch *launch)
{
	if (!find_scene(launch->name))
		return false;
	uint32_t bytes;
	const NTSTATUS status = files_read(launch->name, SCENE_MAX_BYTES, &launch->scene_data, &bytes);
	if (!NT_SUCCESS(status)) {
		if (status == STATUS_OBJECT_NAME_NOT_FOUND)
			xsdk_log_write("splat: %s isn't there: 0x%08X", launch->name, (unsigned)status);
		return loaded(launch->name, false);
	}
	char reason[SCENE_REASON_BYTES];
	if (!scene_parse(launch->scene_data, bytes, &launch->scene, reason)) {
		xsdk_log_write("splat: %s: %s", launch->name, reason);
		return loaded(launch->name, false);
	}
	xsdk_log_write("splat: %s: %u Splats in %u Chunks", launch->name, (unsigned)launch->scene.splat_count,
		(unsigned)launch->scene.chunk_count);
	return loaded(launch->name, true);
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
	uint32_t bytes;
	const NTSTATUS status = files_read(pixels_name, PIXELS_MAX_BYTES, &launch->pixels_data, &bytes);
	if (status == STATUS_OBJECT_NAME_NOT_FOUND) {
		xsdk_log_write("splat: no %s, so no check run; drawing from the Start camera", pixels_name);
		return true;
	}
	if (!NT_SUCCESS(status))
		return loaded(pixels_name, false);
	char reason[PIXELS_REASON_BYTES];
	if (!pixels_parse(launch->pixels_data, bytes, &launch->expected, reason)) {
		xsdk_log_write("splat: %s: %s", pixels_name, reason);
		return loaded(pixels_name, false);
	}
	const ExpectedPixels *const expected = &launch->expected;
	const Camera *const camera = &expected->camera;
	if (camera->width != FRAME_WIDTH || camera->height != FRAME_HEIGHT || expected->tolerance > MAX_TOLERANCE) {
		xsdk_log_write("splat: %s: a %ux%u frame within %u, where the title draws %ux%u", pixels_name,
			(unsigned)camera->width, (unsigned)camera->height, (unsigned)expected->tolerance, (unsigned)FRAME_WIDTH,
			(unsigned)FRAME_HEIGHT);
		return loaded(pixels_name, false);
	}
	for (uint32_t i = 0; i < expected->pixel_count; i++) {
		const ExpectedPixel pixel = pixels_at(expected, i);
		if (pixel.x >= FRAME_WIDTH || pixel.y >= FRAME_HEIGHT) {
			xsdk_log_write("splat: %s: pixel %u at (%u, %u) is outside the frame", pixels_name, (unsigned)i,
				(unsigned)pixel.x, (unsigned)pixel.y);
			return loaded(pixels_name, false);
		}
	}
	xsdk_log_write("splat: %s: %u pixels from (%.3f, %.3f, %.3f) towards (%.3f, %.3f, %.3f)", pixels_name,
		(unsigned)expected->pixel_count, (double)camera->eye[0], (double)camera->eye[1], (double)camera->eye[2],
		(double)camera->target[0], (double)camera->target[1], (double)camera->target[2]);
	launch->checking = true;
	launch->camera = *camera;
	return loaded(pixels_name, true);
}

// The corners and Draw records into GPU memory, which takes volatile 32-bit stores (xsdk docs/PITFALLS.md).
static bool upload(Launch *launch)
{
	const uint32_t splat_count = launch->scene.splat_count;
	const uint32_t bytes = RECORDS_OFFSET + splat_count * DRAW_RECORD_BYTES;
	launch->memory = xsdk_gpu_alloc(bytes);
	if (!launch->memory) {
		xsdk_log_write("splat: xsdk_gpu_alloc of %u bytes failed", (unsigned)bytes);
		return false;
	}
	static const float corners[CORNERS][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, -1 }, { 1, 1 }, { -1, 1 } };
	uint32_t words[CORNERS_BYTES / 4];
	memcpy(words, corners, sizeof corners);
	for (uint32_t i = 0; i < CORNERS_BYTES / 4; i++)
		launch->memory[i] = words[i];
	volatile uint32_t *const records = launch->memory + RECORDS_OFFSET / 4;
	for (uint32_t s = 0; s < splat_count; s++) {
		uint32_t record[DRAW_RECORD_WORDS];
		scene_draw_record(&launch->scene, s, record);
		for (uint32_t w = 0; w < DRAW_RECORD_WORDS; w++)
			records[s * DRAW_RECORD_WORDS + w] = record[w];
	}
	xsdk_gpu_invalidate(xsdk_gpu_address(launch->memory), bytes);
	launch->splat_count = splat_count;
	return true;
}

// Loads what this launch draws. False, with the failure logged as a FAIL, if it can't draw the Scene.
static bool prepare(Launch *launch)
{
	if (!load_scene(launch) || !load_expected_pixels(launch))
		return false;
	const Scene *const scene = &launch->scene;
	launch->background_argb =
		0xFF000000u | (uint32_t)scene->background[0] << 16 | (uint32_t)scene->background[1] << 8 | scene->background[2];
	if (!launch->checking) {
		launch->camera = (Camera){ .fov_y = default_fov_y, .near = default_near, .far = default_far,
			.width = FRAME_WIDTH, .height = FRAME_HEIGHT };
		memcpy(launch->camera.eye, scene->start_position, sizeof launch->camera.eye);
		memcpy(launch->camera.target, scene->start_target, sizeof launch->camera.target);
	}
	if (!camera_constants(&launch->camera, launch->constants)) {
		xsdk_log_write("splat: the camera looks straight up or down, or at its own eye");
		check("the camera can be drawn from", false);
		return false;
	}
	if (!upload(launch)) {
		check("the Draw records uploaded", false);
		return false;
	}
	return true;
}

static void draw(const Launch *launch, const XsdkShader *vertex, const XsdkShader *pixel, const XsdkBlendState *blend,
	uint32_t address)
{
	// The target and the resolve both undo blending and the shaders, so they are set again each frame.
	xsdk_gpu_set_target(FRAME_WIDTH, FRAME_HEIGHT);
	if (launch->splat_count) {
		xsdk_gpu_set_shaders(vertex, pixel);
		xsdk_built_shader_set_literals(&splat_vert);
		xsdk_built_shader_set_literals(&splat_frag);
		xsdk_gpu_set_vertex_constants(SPLAT_VERT_PUSH, launch->constants, SPLAT_VERT_PUSH_REGISTERS);
		xsdk_gpu_set_blend(blend);
		const uint32_t base = xsdk_gpu_address(launch->memory);
		xsdk_gpu_set_vertices(0, base, CORNERS_BYTES);
		xsdk_gpu_set_vertices(1, base + RECORDS_OFFSET, launch->splat_count * DRAW_RECORD_BYTES);
		xsdk_gpu_draw_instanced(XSDK_PRIMITIVE_TRIANGLE_LIST, CORNERS, 0, launch->splat_count);
	}
	// Copies the frame into the front buffer, then clears eDRAM to the background for the next one.
	xsdk_gpu_resolve(address, FRAME_WIDTH, FRAME_HEIGHT, launch->background_argb);
}

// Draws until Back. Returns whether frame 1 was drawn and, in a check run, checked.
static bool draw_until_back(
	const Launch *launch, const XsdkShader *vertex, const XsdkShader *pixel, const XsdkBlendState *blend)
{
	bool checked = false;
	for (uint32_t frame = 0;; frame++) {
		INPUT_STATE input = { 0 };
		if (XamInputGetState(0, 0, &input) == ERROR_SUCCESS && input.gamepad.buttons & INPUT_GAMEPAD_BACK)
			return checked;
		uint32_t address;
		const NTSTATUS status = xsdk_present_begin(&address, BEGIN_TIMEOUT_MS);
		if (!NT_SUCCESS(status)) {
			xsdk_log_write("splat: xsdk_present_begin failed: 0x%08X", (unsigned)status);
			return checked;
		}
		draw(launch, vertex, pixel, blend, address);
		// Frame 0's background is whatever eDRAM held, so the checks look at frame 1.
		if (frame == 1 && launch->checking)
			checked = check_frame(launch, address);
		xsdk_present_end();
	}
}

int main(void)
{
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
	launch.background_argb = 0xFF000000u;
	// A Scene that can't be drawn leaves an empty frame until Back; ticket 05 gives it an error screen.
	const bool drawable = prepare(&launch);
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
		checked = draw_until_back(&launch, &vertex, &pixel, &blend);
	else
		xsdk_log_write("splat: the display gave %ux%u, not %ux%u", (unsigned)width, (unsigned)height,
			(unsigned)FRAME_WIDTH, (unsigned)FRAME_HEIGHT);
	// A check run that ends before its checks have looked at a frame has proved nothing.
	if (launch.checking && !checked)
		check("a frame was drawn and checked", false);
	xsdk_present_close();
	if (launch.memory)
		xsdk_gpu_free(launch.memory);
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

static bool within_tolerance(uint32_t actual, uint32_t expected, uint32_t tolerance)
{
	for (uint32_t shift = 0; shift <= 16; shift += 8) {
		const int difference = (int)(actual >> shift & 0xFF) - (int)(expected >> shift & 0xFF);
		if (difference > (int)tolerance || difference < -(int)tolerance)
			return false;
	}
	return true;
}

// Checks each expected pixel of a frame the GPU has been asked to resolve to address. Returns whether it could look.
static bool check_frame(const Launch *launch, uint32_t address)
{
	NTSTATUS status = xsdk_gpu_wait(xsdk_gpu_fence(), FENCE_TIMEOUT_MS);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: xsdk_gpu_wait failed: 0x%08X", (unsigned)status);
		return false;
	}
	// The frame lies in memory as a tiled texture does, so a download untiles it, and holds each pixel's bytes B, G, R,
	// then A (xsdk docs/HARDWARE.md, "A title's buffer on screen").
	XsdkTexture frame;
	status = xsdk_texture_init(&frame, XSDK_FORMAT_A8R8G8B8, FRAME_WIDTH, FRAME_HEIGHT, 1, true);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: xsdk_texture_init failed: 0x%08X", (unsigned)status);
		return false;
	}
	xsdk_texture_attach(&frame, xsdk_present_pixels(address));
	const ExpectedPixels *const pixels = &launch->expected;
	for (uint32_t i = 0; i < pixels->pixel_count; i++) {
		const ExpectedPixel expected = pixels_at(pixels, i);
		static uint32_t row[FRAME_WIDTH];
		xsdk_texture_download_rows(&frame, 0, expected.y, 1, row, sizeof row);
		const uint32_t actual = __builtin_bswap32(row[expected.x]) & 0xFFFFFF;
		const bool passed = within_tolerance(actual, expected.rgb, pixels->tolerance);
		if (!passed)
			xsdk_log_write("splat: pixel (%u, %u) held %06X, expected %06X within %u", (unsigned)expected.x,
				(unsigned)expected.y, (unsigned)actual, (unsigned)expected.rgb, (unsigned)pixels->tolerance);
		char name[FILES_NAME_BYTES + 48];
		snprintf(name, sizeof name, "%s: pixel (%u, %u) is %06X", launch->name, (unsigned)expected.x,
			(unsigned)expected.y, (unsigned)expected.rgb);
		check(name, passed);
	}
	return true;
}
