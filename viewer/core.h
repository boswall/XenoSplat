// The drawing core, which the Check title is built from and the Viewer will be: it loads a Scene file, starts the sort
// workers over it, draws its frames, and tears it down. It knows nothing of checks, screens or pads.
//
// The GPU layer holds no locks, so every call here is the drawing thread's. A CoreScene is torn down by core_unload,
// which waits for the GPU to finish with its buffers, stops its sort workers, then frees; it can be called again and
// again, and a CoreScene torn down can be loaded again, with the same Scene file or another.
#ifndef SPLAT_CORE_H
#define SPLAT_CORE_H

#include <stdbool.h>
#include <stdint.h>

#include "camera.h"
#include "cull.h"
#include "files.h"
#include "scene.h"
#include "sort.h"
#include "xsdk/gpu.h"
#include "xsdk/kernel.h"
#include "xsdk/shader.h"

enum {
	CORE_FRAME_WIDTH = 1280,
	CORE_FRAME_HEIGHT = 720,
	// How long a title waits for a frame to begin: the Guide's first opening held one up 2.7 s (xsdk
	// docs/HARDWARE.md, "The Guide, milestone 37").
	CORE_BEGIN_TIMEOUT_MS = 5000,
	// A load failure in words: what failed, the reason and the status.
	CORE_ERROR_BYTES = FILES_NAME_BYTES + SCENE_REASON_BYTES + 64,
};

// What a Scene file was found to be: not a Scene file the title takes, which isn't a failed call. NT's
// STATUS_FILE_CORRUPT_ERROR (Wine, include/ntstatus.h), which xsdk's kernel.h doesn't name.
#define CORE_FILE_CORRUPT ((NTSTATUS)0xC0000102)

// What draws every Scene: the shaders, their layout and the blend, made once the GPU is open.
typedef struct {
	XsdkShader vertex;
	XsdkShader pixel;
	XsdkBlendState blend;
} Core;

// One loaded Scene: its file, its Draw records, its GPU memory and its sort.
typedef struct {
	bool loaded;
	// Set when a teardown couldn't finish (the GPU never passed its fence, or the sort's workers are stuck): what they
	// may still read is left allocated, and the CoreScene takes no more loads.
	bool stuck;
	char name[FILES_NAME_BYTES];
	uint8_t *data;
	Scene scene;
	uint32_t splat_count;
	// The Scene's background as the resolve clears to it, and free flight's speed at full stick, metres a second.
	uint32_t background_argb;
	float speed;
	// The Draw records in the Scene file's order, 16-byte aligned, for the sort to copy from.
	uint32_t *records;
	// The corners, then the two instance buffers the sort fills, in one block of GPU memory.
	volatile uint32_t *memory;
	volatile uint32_t *buffers[SORT_BUFFERS];
	// The quad's indices, repeated for as many Splats as one draw packet takes (xsdk gpu.h).
	volatile uint32_t *indices;
	XsdkRepeatedIndices quad_indices;
	// The Chunks' boxes, which the drawing thread culls each frame.
	ChunkBox *boxes;
	Sorter sorter;
} CoreScene;

// Loads the shaders and makes the blend; the GPU open. Failures are logged with their call and status.
NTSTATUS core_open(Core *core);
// Frees the shaders.
void core_close(Core *core);

// Loads the Scene file name (relative to the title's folder) into scene, which holds no Scene, and starts its sort.
// False, with what failed, why and the status in error, and everything it took freed, if it can't; each failed call is
// logged with its status as well.
bool core_load(CoreScene *scene, const char *name, char error[CORE_ERROR_BYTES]);

// The Scene's Start camera, as free flight opens at it: 60 degrees vertical, with planes from the Scene's size.
void core_start_camera(const CoreScene *scene, Camera *camera);

// Draws the loaded Scene into the render target from camera, whose constants (camera_constants) are given, and fences
// the draw. Sets the render target first, which every frame needs after the last resolve. With exact, waits until the
// order drawn is this camera's. Returns the Splats drawn, those in the visible Chunks, and what the sort took in.
uint32_t core_draw(const Core *core, CoreScene *scene, const Camera *camera, const float *constants, bool exact,
	SortTaken *taken);

// Tears the Scene down: waits for the GPU to pass every draw queued so far, stops the sort's workers, then frees its
// memory. Safe on a CoreScene that holds no Scene, and to call again. Gives what its sorts did; zeroes when it held
// none.
SortCounts core_unload(CoreScene *scene);

#endif
