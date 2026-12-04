// splat: the Gaussian splat viewer. For now it draws one Splat, round and fixed on screen, blended back to front with
// premultiplied alpha over the background, and checks its pixels against values worked out by hand. It runs until
// Back, or until the title is left through the Guide's Xbox Home.

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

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
#ifdef VIEWER_BREAK
	// Broken on purpose: the background the frame is cleared to isn't the one the checks expect.
	BACKGROUND_ARGB = 0xFF2040A0,
#else
	BACKGROUND_ARGB = 0xFF204060,
#endif
	// A quad of two triangles reaching 3 standard deviations from the Splat's centre each way.
	CORNERS = 6,
	// x and y on screen, x and y from the centre in standard deviations, then red, green, blue and opacity:
	// splat.vert's a_position, a_offset (TEXCOORD) and a_color (COLOR).
	VERTEX_FLOATS = 8,
	STRIDE_BYTES = VERTEX_FLOATS * 4,
	SIGMAS_OFFSET_BYTES = 8,
	COLOR_OFFSET_BYTES = 16,
	VERTICES_BYTES = CORNERS * STRIDE_BYTES,
	// The checks' fixed draw: a Splat centred on the frame, 40 pixels to a standard deviation.
	CENTRE_X = FRAME_WIDTH / 2,
	CENTRE_Y = FRAME_HEIGHT / 2,
	SIGMA_PIXELS = 40,
};

static const float extent_sigmas = 3.0f;
static const float colour[4] = { 1.0f, 0.5f, 0.25f, 0.8f };

// The vertex shader's inputs. Each element goes to the input whose location has its usage: 0 POSITION, 1 COLOR,
// 2 TEXCOORD (xenos-toolchain/docs/xsc.md, "Interface conventions").
static const XsdkVertexElement layout[] = {
	{ .usage = XSDK_USAGE_POSITION, .format = XSDK_VERTEX_FLOAT2, .offset_bytes = 0 },
	{ .usage = XSDK_USAGE_TEXCOORD, .format = XSDK_VERTEX_FLOAT2, .offset_bytes = SIGMAS_OFFSET_BYTES },
	{ .usage = XSDK_USAGE_COLOR, .format = XSDK_VERTEX_FLOAT4, .offset_bytes = COLOR_OFFSET_BYTES },
};

// The checks, below main.
static bool check_frame(uint32_t address);
static void check(const char *name, bool passed);
static int finish(int status);

static void write_vertices(volatile uint32_t *vertices)
{
	// The quad's corners in standard deviations from the centre, two triangles.
	static const float corner_sigmas[CORNERS][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, -1 }, { 1, 1 }, { -1, 1 } };
	float corners[CORNERS][VERTEX_FLOATS];
	for (uint32_t i = 0; i < CORNERS; i++) {
		const float dx = corner_sigmas[i][0] * extent_sigmas;
		const float dy = corner_sigmas[i][1] * extent_sigmas;
		// Pixels to -1..1: x grows right, y grows down the frame but up the screen's -1..1.
		const float corner[VERTEX_FLOATS] = { (CENTRE_X + dx * SIGMA_PIXELS) / FRAME_WIDTH * 2.0f - 1.0f,
			1.0f - (CENTRE_Y + dy * SIGMA_PIXELS) / FRAME_HEIGHT * 2.0f, dx, dy, colour[0], colour[1], colour[2],
			colour[3] };
		memcpy(corners[i], corner, sizeof corner);
	}
	uint32_t words[VERTICES_BYTES / 4];
	memcpy(words, corners, sizeof corners);
	// GPU memory takes volatile 32-bit stores (xsdk docs/PITFALLS.md).
	for (uint32_t i = 0; i < VERTICES_BYTES / 4; i++)
		vertices[i] = words[i];
	xsdk_gpu_invalidate(xsdk_gpu_address(vertices), VERTICES_BYTES);
}

static void draw(const XsdkShader *vertex, const XsdkShader *pixel, const XsdkBlendState *blend, uint32_t vertices,
	uint32_t address)
{
	// The target and the resolve both undo blending, so it is set again each frame.
	xsdk_gpu_set_target(FRAME_WIDTH, FRAME_HEIGHT);
	xsdk_gpu_set_shaders(vertex, pixel);
	xsdk_built_shader_set_literals(&splat_vert);
	xsdk_built_shader_set_literals(&splat_frag);
	xsdk_gpu_set_blend(blend);
	xsdk_gpu_set_vertices(0, vertices, VERTICES_BYTES);
	xsdk_gpu_draw(XSDK_PRIMITIVE_TRIANGLE_LIST, CORNERS);
	// Copies the frame into the front buffer, then clears eDRAM to the background for the next one.
	xsdk_gpu_resolve(address, FRAME_WIDTH, FRAME_HEIGHT, BACKGROUND_ARGB);
}

// Draws until Back. Returns whether frame 1 was drawn and checked.
static bool run(
	const XsdkShader *vertex, const XsdkShader *pixel, const XsdkBlendState *blend, volatile uint32_t *vertices)
{
	write_vertices(vertices);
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
		draw(vertex, pixel, blend, xsdk_gpu_address(vertices), address);
		// Frame 0's background is whatever eDRAM held, so the checks look at frame 1.
		if (frame == 1)
			checked = check_frame(address);
		xsdk_present_end();
	}
}

int main(void)
{
	xsdk_log_write("splat: one Splat over the background; press Back to end");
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
	if (NT_SUCCESS(status))
		status = xsdk_shader_load(&pixel, splat_frag.container, splat_frag.container_bytes);
	if (NT_SUCCESS(status))
		status = xsdk_shader_set_vertex_layout(
			&vertex, layout, sizeof layout / sizeof layout[0], (const uint32_t[]){ STRIDE_BYTES });
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: loading the shaders failed: 0x%08X", (unsigned)status);
		return finish(1);
	}
	// Back to front, premultiplied: the frame becomes colour * alpha + frame * (1 - alpha).
	XsdkBlendState blend;
	xsdk_gpu_blend_state(&blend,
		&(XsdkBlend){
#ifdef VIEWER_BREAK
			// Broken on purpose: alpha applied twice, as if the shader's colour weren't premultiplied.
			.color_source = XSDK_BLEND_SRC_ALPHA,
#else
			.color_source = XSDK_BLEND_ONE,
#endif
			.color_dest = XSDK_BLEND_ONE_MINUS_SRC_ALPHA,
			.color_op = XSDK_BLEND_OP_ADD,
			.alpha_source = XSDK_BLEND_ONE,
			.alpha_dest = XSDK_BLEND_ONE_MINUS_SRC_ALPHA,
			.alpha_op = XSDK_BLEND_OP_ADD,
			.write_mask = XSDK_WRITE_ALL,
		});
	volatile uint32_t *const vertices = xsdk_gpu_alloc(VERTICES_BYTES);
	if (!vertices) {
		xsdk_log_write("splat: xsdk_gpu_alloc failed");
		return finish(1);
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
		checked = run(&vertex, &pixel, &blend, vertices);
	else
		xsdk_log_write("splat: the display gave %ux%u, not %ux%u", (unsigned)width, (unsigned)height,
			(unsigned)FRAME_WIDTH, (unsigned)FRAME_HEIGHT);
	// A run that ends before its checks have looked at a frame has proved nothing.
	if (!checked)
		check("one Splat: a frame was drawn and checked", false);
	xsdk_present_close();
	xsdk_gpu_free(vertices);
	xsdk_shader_free(&pixel);
	xsdk_shader_free(&vertex);
	status = xsdk_gpu_close();
	if (!NT_SUCCESS(status))
		xsdk_log_write("splat: xsdk_gpu_close failed: 0x%08X", (unsigned)status);
	xsdk_log_write("splat: done");
	return finish(0);
}

// The checks: what the title can tell of itself from the log, as it can't see the screen.

enum {
	// Per channel, out of 255: the spec's tolerance for a drawn pixel.
	TOLERANCE = 4,
};

typedef struct {
	const char *name;
	uint32_t x;
	uint32_t y;
	// 0xRRGGBB.
	uint32_t rgb;
} ExpectedPixel;

// Worked out by hand: alpha = 0.8 exp(-d^2 / 2) at d standard deviations; each channel is
// 255 * colour * alpha + background * (1 - alpha), the background (32, 64, 96). Pixel centres sit on whole
// coordinates, as on D3D9 (xsdk docs/HARDWARE.md, "Triangle fans, and raster facts through vulkan4xenon"), so pixel
// (CENTRE_X, CENTRE_Y) is the Splat's centre.
static const ExpectedPixel expected_pixels[] = {
	// alpha 0.8: (204 + 6.4, 102 + 12.8, 51 + 19.2)
	{ "the Splat's centre", CENTRE_X, CENTRE_Y, 0xD27346 },
	// 1 sigma right, alpha 0.4852: (123.7 + 16.5, 61.9 + 32.9, 30.9 + 49.4)
	{ "1 sigma right of the centre", CENTRE_X + SIGMA_PIXELS, CENTRE_Y, 0x8C5F50 },
	// 2 sigma down, alpha 0.1083: (27.6 + 28.5, 13.8 + 57.1, 6.9 + 85.6)
	{ "2 sigma below the centre", CENTRE_X, CENTRE_Y + 2 * SIGMA_PIXELS, 0x38475D },
	// 3.5 sigma right: outside the quad, so the background exactly
	{ "3.5 sigma right of the centre", CENTRE_X + 7 * SIGMA_PIXELS / 2, CENTRE_Y, 0x204060 },
	{ "the frame's corner", 20, 20, 0x204060 },
};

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

static bool within_tolerance(uint32_t actual, uint32_t expected)
{
	for (uint32_t shift = 0; shift <= 16; shift += 8) {
		const int difference = (int)(actual >> shift & 0xFF) - (int)(expected >> shift & 0xFF);
		if (difference > TOLERANCE || difference < -TOLERANCE)
			return false;
	}
	return true;
}

// Checks each expected pixel of a frame the GPU has been asked to resolve to address. Returns whether it could look.
static bool check_frame(uint32_t address)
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
	for (uint32_t i = 0; i < sizeof expected_pixels / sizeof expected_pixels[0]; i++) {
		const ExpectedPixel *const expected = &expected_pixels[i];
		static uint32_t row[FRAME_WIDTH];
		xsdk_texture_download_rows(&frame, 0, expected->y, 1, row, sizeof row);
		const uint32_t actual = __builtin_bswap32(row[expected->x]) & 0xFFFFFF;
		const bool passed = within_tolerance(actual, expected->rgb);
		if (!passed)
			xsdk_log_write("splat: pixel (%u, %u) held %06X, expected %06X within %u", (unsigned)expected->x,
				(unsigned)expected->y, (unsigned)actual, (unsigned)expected->rgb, (unsigned)TOLERANCE);
		char name[96];
		snprintf(name, sizeof name, "one Splat: %s", expected->name);
		check(name, passed);
	}
	return true;
}
