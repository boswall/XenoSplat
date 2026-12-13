// The backdrop the pause menu and info page draw over: the last frame of the flight, kept as a texture and drawn
// dimmed, so the Scene needn't be drawn or sorted while they show.
#ifndef SPLAT_BACKDROP_H
#define SPLAT_BACKDROP_H

#include <stdint.h>

#include "xsdk/gpu.h"
#include "xsdk/kernel.h"
#include "xsdk/shader.h"
#include "xsdk/texture.h"

typedef struct {
	XsdkShader vertex;
	XsdkShader pixel;
	XsdkTexture frame;
	XsdkSamplerState sampler;
	XsdkBlendState blend;
	XsdkDepthStencilState depth_stencil;
	XsdkRasterState raster;
	volatile uint32_t *vertices;
	volatile uint32_t *texels;
} Backdrop;

// The share of each channel the dimmed backdrop keeps.
#define BACKDROP_DIM 0.4f

// Loads the shaders and makes the frame's texture, CORE_FRAME_WIDTH by CORE_FRAME_HEIGHT, after xsdk_gpu_open. A
// failure is logged with its call and status, and whatever was made is freed.
NTSTATUS backdrop_open(Backdrop *backdrop);
// Waits for the GPU to finish with it, then frees it; safe on one that didn't open.
void backdrop_close(Backdrop *backdrop);
// Copies the frame drawn so far in eDRAM into the backdrop, clearing eDRAM to clear_argb. The target is unset after.
void backdrop_keep(const Backdrop *backdrop, uint32_t clear_argb);
// Draws the backdrop dimmed over the whole frame, setting the target first.
void backdrop_draw(const Backdrop *backdrop);

#endif
