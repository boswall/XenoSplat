#include "backdrop.h"

#include <string.h>

#include "core.h"
#include "splat_core_shaders.h"
#include "xsdk/log.h"

enum {
	// Two triangles over the frame, each corner a position and a texture coordinate, 4 floats.
	CORNERS = 6,
	CORNER_FLOATS = 4,
	STRIDE_BYTES = CORNER_FLOATS * 4,
	WAIT_TIMEOUT_MS = 1000,
};

// Clip space's corners and the frame's: the frame's top left is clip space's (-1, 1).
static const float corners[CORNERS * CORNER_FLOATS] = {
	-1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 0.0f, -1.0f, -1.0f, 0.0f, 1.0f,
	1.0f, 1.0f, 1.0f, 0.0f, 1.0f, -1.0f, 1.0f, 1.0f, -1.0f, -1.0f, 0.0f, 1.0f,
};

// The vertex shader's inputs, by location: 0 a position, 2 the texture coordinates (xenos-toolchain/docs/xsc.md,
// "Interface conventions").
static const XsdkVertexElement layout[] = {
	{ .usage = XSDK_USAGE_POSITION, .format = XSDK_VERTEX_FLOAT2, .offset_bytes = 0 },
	{ .usage = XSDK_USAGE_TEXCOORD, .format = XSDK_VERTEX_FLOAT2, .offset_bytes = 8 },
};

NTSTATUS backdrop_open(Backdrop *backdrop)
{
	memset(backdrop, 0, sizeof *backdrop);
	NTSTATUS status = xsdk_shader_load(&backdrop->vertex, backdrop_vert.container, backdrop_vert.container_bytes);
	if (NT_SUCCESS(status))
		status = xsdk_shader_load(&backdrop->pixel, backdrop_frag.container, backdrop_frag.container_bytes);
	if (NT_SUCCESS(status))
		status = xsdk_shader_set_vertex_layout(
			&backdrop->vertex, layout, sizeof layout / sizeof layout[0], (const uint32_t[]){ STRIDE_BYTES });
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: loading the backdrop's shaders failed: 0x%08X", (unsigned)status);
		backdrop_close(backdrop);
		return status;
	}
	// The frame as a resolve leaves it: tiled, 32-bit ARGB (xsdk docs/HARDWARE.md, "Render to texture, milestone 8").
	status = xsdk_texture_create(&backdrop->frame, XSDK_FORMAT_A8R8G8B8, CORE_FRAME_WIDTH, CORE_FRAME_HEIGHT, 1, true);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: xsdk_texture_create for the backdrop failed: 0x%08X", (unsigned)status);
		backdrop_close(backdrop);
		return status;
	}
	backdrop->vertices = xsdk_gpu_alloc(sizeof corners);
	if (!backdrop->vertices) {
		xsdk_log_write("splat: xsdk_gpu_alloc(%u) for the backdrop failed: 0x%08X", (unsigned)sizeof corners,
			(unsigned)STATUS_NO_MEMORY);
		backdrop_close(backdrop);
		return STATUS_NO_MEMORY;
	}
	for (uint32_t i = 0; i < CORNERS * CORNER_FLOATS; i++) {
		uint32_t word;
		memcpy(&word, &corners[i], 4);
		backdrop->vertices[i] = word;
	}
	xsdk_gpu_invalidate(xsdk_gpu_address(backdrop->vertices), sizeof corners);
	const XsdkSampler sampler = { .mag_filter = XSDK_FILTER_POINT,
		.min_filter = XSDK_FILTER_POINT,
		.mip_filter = XSDK_FILTER_POINT,
		.address_u = XSDK_ADDRESS_CLAMP,
		.address_v = XSDK_ADDRESS_CLAMP };
	xsdk_texture_sampler_state(&backdrop->sampler, &sampler);
	xsdk_gpu_blend_state(&backdrop->blend, &(const XsdkBlend){ .color_source = XSDK_BLEND_ONE,
		.color_dest = XSDK_BLEND_ZERO,
		.color_op = XSDK_BLEND_OP_ADD,
		.alpha_source = XSDK_BLEND_ONE,
		.alpha_dest = XSDK_BLEND_ZERO,
		.alpha_op = XSDK_BLEND_OP_ADD,
		.write_mask = XSDK_WRITE_ALL });
	xsdk_gpu_depth_stencil_state(&backdrop->depth_stencil, &(const XsdkDepthStencil){ .depth_test = false });
	xsdk_gpu_raster_state(&backdrop->raster, &(const XsdkRaster){ .cull = XSDK_CULL_NONE });
	return STATUS_SUCCESS;
}

void backdrop_close(Backdrop *backdrop)
{
	// Every draw from it and resolve into it was queued before this fence.
	const NTSTATUS status = xsdk_gpu_wait(xsdk_gpu_fence(), WAIT_TIMEOUT_MS);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: xsdk_gpu_wait before freeing the backdrop failed, so it is kept: 0x%08X",
			(unsigned)status);
		return;
	}
	if (backdrop->vertices)
		xsdk_gpu_free(backdrop->vertices);
	if (backdrop->frame.texels)
		xsdk_texture_free(&backdrop->frame);
	if (backdrop->pixel.microcode)
		xsdk_shader_free(&backdrop->pixel);
	if (backdrop->vertex.microcode)
		xsdk_shader_free(&backdrop->vertex);
	memset(backdrop, 0, sizeof *backdrop);
}

void backdrop_keep(const Backdrop *backdrop, uint32_t clear_argb)
{
	xsdk_gpu_resolve_texture(&backdrop->frame, clear_argb);
}

void backdrop_draw(const Backdrop *backdrop)
{
	// A resolve leaves no target, shaders or texture slot 0 behind, so each draw sets them again.
	xsdk_gpu_set_target(CORE_FRAME_WIDTH, CORE_FRAME_HEIGHT);
	xsdk_gpu_set_shaders(&backdrop->vertex, &backdrop->pixel);
	xsdk_built_shader_set_literals(&backdrop_vert);
	xsdk_built_shader_set_literals(&backdrop_frag);
#ifdef VIEWER_BREAK_DIM
	// Broken on purpose: the backdrop drawn black, as if nothing were kept.
	const float dim[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
#else
	const float dim[4] = { BACKDROP_DIM, BACKDROP_DIM, BACKDROP_DIM, 1.0f };
#endif
	xsdk_gpu_set_pixel_constants(BACKDROP_FRAG_PUSH, dim, BACKDROP_FRAG_PUSH_REGISTERS);
	xsdk_gpu_set_texture(BACKDROP_FRAG_SAMPLER_0_0, &backdrop->frame, &backdrop->sampler);
	xsdk_gpu_set_blend(&backdrop->blend);
	xsdk_gpu_set_depth_stencil(&backdrop->depth_stencil);
	xsdk_gpu_set_raster(&backdrop->raster);
	xsdk_gpu_set_vertices(0, xsdk_gpu_address(backdrop->vertices), sizeof corners);
	xsdk_gpu_draw(XSDK_PRIMITIVE_TRIANGLE_LIST, CORNERS);
}
