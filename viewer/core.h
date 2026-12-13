// The drawing core, which both titles are built from: it loads a Scene file, starts the sort workers over it, draws
// its frames, and tears it down. It knows nothing of checks, screens or pads.
//
// A load is two halves: core_read, which reads the file, checks it and expands its Draw records, makes no GPU call and
// can run on any thread; then core_upload, the drawing thread's. The GPU layer holds no locks, so every other call
// here is the drawing thread's. A CoreScene is torn down by core_unload, which waits for the GPU to finish with its
// buffers, stops its sort workers, then frees; it can be called again and again, and a CoreScene torn down can be
// loaded again, with the same Scene file or another. A CoreScene doesn't move once loaded: its sort's workers hold
// its address.
#ifndef SPLAT_CORE_H
#define SPLAT_CORE_H

#include <stdbool.h>
#include <stddef.h>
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
	// Why a load failed, in words a person reads.
	CORE_REASON_BYTES = SCENE_REASON_BYTES + 64,
	// A load failure for a log: what failed, the reason and the status.
	CORE_ERROR_BYTES = FILES_NAME_BYTES + CORE_REASON_BYTES + 32,
	// A Scene's title as its loading shows it.
	CORE_TITLE_BYTES = 128,
};

// What a Scene file was found to be: not a Scene file the title takes, which isn't a failed call. NT's
// STATUS_FILE_CORRUPT_ERROR (Wine, include/ntstatus.h), which xsdk's kernel.h doesn't name.
#define CORE_FILE_CORRUPT ((NTSTATUS)0xC0000102)

// Why a load failed: the status of what failed (STATUS_NO_MEMORY when memory ran out, CORE_FILE_CORRUPT for a file
// that isn't a Scene file the title takes), and the reason in words, such as "it's cut short: 376 bytes, the header
// says 384".
typedef struct {
	NTSTATUS status;
	char reason[CORE_REASON_BYTES];
} CoreFailure;

// How far core_read has got: the file's bytes read, then its Splats expanded into Draw records, and the Scene's title
// once its Scene info has been read. Written by the reading thread and read by any, through core_progress_*.
typedef struct {
	uint32_t file_bytes;
	uint32_t bytes_read;
	uint32_t splat_count;
	uint32_t splats_expanded;
	uint32_t titled;
	char title[CORE_TITLE_BYTES];
} CoreProgress;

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
	uint32_t file_bytes;
	Scene scene;
	uint32_t splat_count;
	// The Scene's background as the resolve clears to it, and free flight's speed at full stick, metres a second.
	uint32_t background_argb;
	float speed;
	// The Draw records in the Scene file's order, 16-byte aligned, for the sort to copy from.
	uint32_t *records;
	// The bytes of it that core_cap_memory counts.
	uint32_t counted_bytes;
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

// The first half of a load, on any thread: reads the Scene file name (relative to the title's folder) into scene,
// which holds no Scene, checks it and expands its Draw records, reporting to progress (if not NULL) as it goes. False,
// with why in failure and everything it took freed, if it can't; each failed call is logged with its status as well.
// Makes no GPU call.
bool core_read(CoreScene *scene, const char *name, CoreProgress *progress, CoreFailure *failure);
// The second half, on the drawing thread: the Scene's GPU memory, then its sort's workers. False, with why in failure
// and everything the load took freed, if it can't.
bool core_upload(CoreScene *scene, CoreFailure *failure);
// Both halves, on the drawing thread. False, with what failed, why and the status in error, if it can't.
bool core_load(CoreScene *scene, const char *name, char error[CORE_ERROR_BYTES]);

// How far a load has got, 0 to 1: reading the file is the first half, expanding its Splats the second.
float core_progress_fraction(const CoreProgress *progress);
// The Scene's title into title, once core_read has read it; false before, or for a Scene with none.
bool core_progress_title(const CoreProgress *progress, char *title, size_t bytes);

// Caps the memory every CoreScene's file, Draw records and GPU memory may take together, bytes; 0, as at the start,
// for none. A load past the cap fails with STATUS_NO_MEMORY as if memory had run out, which is how the Check title
// makes it run out. core_memory_in_use gives what they take now.
void core_cap_memory(uint32_t bytes);
uint32_t core_memory_in_use(void);

// The Scene's Start camera, as free flight opens at it: 60 degrees vertical, with planes from the Scene's size.
void core_start_camera(const CoreScene *scene, Camera *camera);

// Draws the loaded Scene into the render target from camera, whose constants (camera_constants) are given, and fences
// the draw. Sets the render target first, which every frame needs after the last resolve. With exact, waits until the
// order drawn is this camera's. Returns the Splats drawn, those in the visible Chunks, and what the sort took in.
uint32_t core_draw(const Core *core, CoreScene *scene, const Camera *camera, const float *constants, bool exact,
	SortTaken *taken);

// The Chunks the last frame drawn could see, and the Scene's Chunks.
void core_chunks(const CoreScene *scene, uint32_t *visible, uint32_t *count);

// Tears the Scene down: waits for the GPU to pass every draw queued so far, stops the sort's workers, then frees its
// memory. Safe on a CoreScene that holds no Scene, and to call again. Gives what its sorts did; zeroes when it held
// none.
SortCounts core_unload(CoreScene *scene);

#endif
