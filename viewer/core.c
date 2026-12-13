#include "core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "splat_core_shaders.h"
#include "xsdk/gpu.h"
#include "xsdk/log.h"

enum {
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
	// How long a teardown waits for the GPU to pass the Scene's last draws.
	UNLOAD_TIMEOUT_MS = 1000,
};

// Free flight's field of view, degrees vertical, as the Reference renderer's (converter/FORMAT.md). Near is this share
// of the Scene's reach and far this many times it; at full stick the flight crosses the reach in this many seconds.
static const float fov_y = 60.0f;
static const float near_share = 1e-2f;
static const float far_multiple = 4.0f;
static const float crossing_seconds = 8.0f;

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

NTSTATUS core_open(Core *core)
{
	memset(core, 0, sizeof *core);
	NTSTATUS status = xsdk_shader_load(&core->vertex, splat_vert.container, splat_vert.container_bytes);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: xsdk_shader_load(splat.vert) failed: 0x%08X", (unsigned)status);
		return status;
	}
	status = xsdk_shader_load(&core->pixel, splat_frag.container, splat_frag.container_bytes);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: xsdk_shader_load(splat.frag) failed: 0x%08X", (unsigned)status);
		return status;
	}
	status = xsdk_shader_set_vertex_layout(&core->vertex, layout, sizeof layout / sizeof layout[0], strides);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("splat: xsdk_shader_set_vertex_layout failed: 0x%08X", (unsigned)status);
		return status;
	}
	// Back to front, premultiplied: the frame becomes colour * alpha + frame * (1 - alpha).
	xsdk_gpu_blend_state(&core->blend,
		&(XsdkBlend){
			.color_source = XSDK_BLEND_ONE,
			.color_dest = XSDK_BLEND_ONE_MINUS_SRC_ALPHA,
			.color_op = XSDK_BLEND_OP_ADD,
			.alpha_source = XSDK_BLEND_ONE,
			.alpha_dest = XSDK_BLEND_ONE_MINUS_SRC_ALPHA,
			.alpha_op = XSDK_BLEND_OP_ADD,
			.write_mask = XSDK_WRITE_ALL,
		});
	return STATUS_SUCCESS;
}

void core_close(Core *core)
{
	xsdk_shader_free(&core->pixel);
	xsdk_shader_free(&core->vertex);
}

// The memory cap and what every CoreScene counted against it takes now, read and written with atomics: a load reads
// on one thread while the drawing thread uploads or tears down another.
static uint32_t memory_cap;
static uint32_t memory_in_use;

void core_cap_memory(uint32_t bytes)
{
	__atomic_store_n(&memory_cap, bytes, __ATOMIC_RELEASE);
}

uint32_t core_memory_in_use(void)
{
	return __atomic_load_n(&memory_in_use, __ATOMIC_ACQUIRE);
}

// Counts bytes the Scene has taken against the cap: false, with nothing counted, if they would pass it.
static bool count_memory(CoreScene *scene, uint32_t bytes)
{
	const uint32_t cap = __atomic_load_n(&memory_cap, __ATOMIC_ACQUIRE);
	const uint32_t in_use = __atomic_add_fetch(&memory_in_use, bytes, __ATOMIC_ACQ_REL);
	if (cap && (in_use > cap || in_use < bytes)) {
		__atomic_sub_fetch(&memory_in_use, bytes, __ATOMIC_ACQ_REL);
		return false;
	}
	scene->counted_bytes += bytes;
	return true;
}

// Fills failure, frees what the load took, and returns false for the caller to return.
static bool load_failed(CoreScene *scene, NTSTATUS status, const char *reason, CoreFailure *failure)
{
	failure->status = status;
	snprintf(failure->reason, sizeof failure->reason, "%s", reason);
	core_unload(scene);
	return false;
}

// A failure for memory: what couldn't be had, logged with its status as every failed call is.
static bool memory_failed(CoreScene *scene, const char *what, uint64_t bytes, CoreFailure *failure)
{
	xsdk_log_write("splat: %s for %s, %llu bytes, couldn't be had: 0x%08X", what, scene->name,
		(unsigned long long)bytes, (unsigned)STATUS_NO_MEMORY);
	return load_failed(scene, STATUS_NO_MEMORY, "there isn't the memory for it", failure);
}

// What files_read_reporting reports, passed on to the load's progress: the bytes read, and the title as soon as the
// Scene info is in.
static void report_read(void *context, const uint8_t *data, uint32_t read, uint32_t total)
{
	CoreProgress *const progress = context;
	__atomic_store_n(&progress->file_bytes, total, __ATOMIC_RELEASE);
	__atomic_store_n(&progress->bytes_read, read, __ATOMIC_RELEASE);
	SceneHead head;
	if (!__atomic_load_n(&progress->titled, __ATOMIC_ACQUIRE) && scene_head(data, read, &head) &&
		scene_info_value(head.info, head.info_bytes, "title", progress->title, sizeof progress->title))
		__atomic_store_n(&progress->titled, 1, __ATOMIC_RELEASE);
}

// The Draw records, in the Scene file's order, 16-byte aligned for the sort's vector loads.
static bool expand(CoreScene *scene, CoreProgress *progress, CoreFailure *failure)
{
	const uint32_t splat_count = scene->scene.splat_count;
	if (progress)
		__atomic_store_n(&progress->splat_count, splat_count, __ATOMIC_RELEASE);
	const uint64_t records_bytes = (uint64_t)splat_count * DRAW_RECORD_BYTES;
	// The records, then the instance buffers twice over, must fit the address space: a status that isn't memory
	// running out, as dropping the Scene flown wouldn't make room.
	if (records_bytes * (1 + SORT_BUFFERS) > UINT32_MAX - (1u << 20)) {
		xsdk_log_write("splat: %s's %u Splats need more than the address space holds: 0x%08X", scene->name,
			(unsigned)splat_count, (unsigned)STATUS_INSUFFICIENT_RESOURCES);
		return load_failed(scene, STATUS_INSUFFICIENT_RESOURCES, "it's larger than the console's memory", failure);
	}
	if (!count_memory(scene, (uint32_t)records_bytes))
		return memory_failed(scene, "the Draw records, under the memory cap,", records_bytes, failure);
	scene->records = aligned_alloc(16, (size_t)records_bytes);
	if (!scene->records)
		return memory_failed(scene, "aligned_alloc of the Draw records", records_bytes, failure);
#ifdef VIEWER_BREAK_RELOAD
	// Broken on purpose: every load after a run's first leaves its Draw records zero, as if a teardown had freed them
	// under a load that still used them; the reload check's pixels fail.
	static uint32_t loads;
	if (loads++ > 0) {
		memset(scene->records, 0, (size_t)records_bytes);
		return true;
	}
#endif
	enum { REPORT_SPLATS = 4096 };
	for (uint32_t s = 0; s < splat_count; s++) {
		scene_draw_record(&scene->scene, s, scene->records + (size_t)s * DRAW_RECORD_WORDS);
		if (progress && (s + 1) % REPORT_SPLATS == 0)
			__atomic_store_n(&progress->splats_expanded, s + 1, __ATOMIC_RELEASE);
	}
	if (progress)
		__atomic_store_n(&progress->splats_expanded, splat_count, __ATOMIC_RELEASE);
	const uint32_t chunk_count = scene->scene.chunk_count;
	scene->boxes = malloc((size_t)chunk_count * sizeof *scene->boxes);
	if (!scene->boxes)
		return memory_failed(scene, "the Chunks' boxes", (uint64_t)chunk_count * sizeof *scene->boxes, failure);
	for (uint32_t c = 0; c < chunk_count; c++)
		scene_chunk_box(&scene->scene, c, scene->boxes[c].min, scene->boxes[c].max);
	return true;
}

bool core_read(CoreScene *scene, const char *name, CoreProgress *progress, CoreFailure *failure)
{
	*failure = (CoreFailure){ .status = STATUS_SUCCESS };
	if (scene->stuck || scene->loaded) {
		failure->status = STATUS_UNSUCCESSFUL;
		snprintf(failure->reason, sizeof failure->reason, "%s",
			scene->stuck ? "the last Scene's teardown couldn't finish" : "a Scene is loaded already");
		return false;
	}
	memset(scene, 0, sizeof *scene);
	// Loaded from here on, so that a failure part way tears down what it took; until core_upload, that makes no GPU
	// call, as nothing on the GPU is held.
	scene->loaded = true;
	snprintf(scene->name, sizeof scene->name, "%s", name);
	uint32_t bytes;
	// No limit but memory and a file's size: one byte less than the most, as the read takes one more.
	const NTSTATUS status = files_read_reporting(scene->name, UINT32_MAX - 1, &scene->data, &bytes,
		progress ? report_read : NULL, progress);
	if (!NT_SUCCESS(status))
		return load_failed(scene, status, files_read_failure(status), failure);
	scene->file_bytes = bytes;
	if (!count_memory(scene, bytes))
		return memory_failed(scene, "the file, under the memory cap,", bytes, failure);
	char reason[SCENE_REASON_BYTES];
	if (!scene_parse(scene->data, bytes, &scene->scene, reason))
		return load_failed(scene, CORE_FILE_CORRUPT, reason, failure);
	xsdk_log_write("splat: %s: %u Splats in %u Chunks", scene->name, (unsigned)scene->scene.splat_count,
		(unsigned)scene->scene.chunk_count);
	const uint8_t *const background = scene->scene.background;
	scene->background_argb =
		0xFF000000u | (uint32_t)background[0] << 16 | (uint32_t)background[1] << 8 | background[2];
	scene->speed = scene_reach(&scene->scene) / crossing_seconds;
	return expand(scene, progress, failure);
}

// The corners into GPU memory, which takes volatile 32-bit stores (xsdk docs/PITFALLS.md), with room after them for
// the two instance buffers; the quads' indices; then the sort's workers.
bool core_upload(CoreScene *scene, CoreFailure *failure)
{
	*failure = (CoreFailure){ .status = STATUS_SUCCESS };
	const uint32_t splat_count = scene->scene.splat_count;
	const uint32_t records_bytes = splat_count * DRAW_RECORD_BYTES;
	const uint32_t buffer_bytes = (records_bytes + BUFFER_ALIGN - 1) / BUFFER_ALIGN * BUFFER_ALIGN;
	const uint32_t bytes = RECORDS_OFFSET + SORT_BUFFERS * buffer_bytes;
	if (!count_memory(scene, bytes))
		return memory_failed(scene, "the instance buffers, under the memory cap,", bytes, failure);
	scene->memory = xsdk_gpu_alloc(bytes);
	if (!scene->memory)
		return memory_failed(scene, "xsdk_gpu_alloc of the instance buffers", bytes, failure);
	static const float corners[CORNERS][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
	uint32_t words[CORNERS_BYTES / 4];
	memcpy(words, corners, sizeof corners);
	for (uint32_t i = 0; i < CORNERS_BYTES / 4; i++)
		scene->memory[i] = words[i];
	xsdk_gpu_invalidate(xsdk_gpu_address(scene->memory), CORNERS_BYTES);
	static const uint32_t quad[QUAD_INDICES] = { 0, 1, 2, 0, 2, 3 };
	const uint32_t index_bytes = xsdk_gpu_repeated_index_bytes(quad, QUAD_INDICES, 0);
	if (!count_memory(scene, index_bytes))
		return memory_failed(scene, "the quads' indices, under the memory cap,", index_bytes, failure);
	scene->indices = xsdk_gpu_alloc(index_bytes);
	if (!scene->indices)
		return memory_failed(scene, "xsdk_gpu_alloc of the quads' indices", index_bytes, failure);
	xsdk_gpu_repeat_indices(&scene->quad_indices, scene->indices, quad, QUAD_INDICES, 0);
	xsdk_gpu_invalidate(xsdk_gpu_address(scene->indices), index_bytes);
	for (uint32_t b = 0; b < SORT_BUFFERS; b++)
		scene->buffers[b] = scene->memory + (RECORDS_OFFSET + b * buffer_bytes) / 4;
	scene->splat_count = splat_count;
	const NTSTATUS status = sorter_open(&scene->sorter, scene->records, splat_count, scene->boxes,
		scene->scene.chunk_count, scene->scene.chunk_size, scene->buffers);
	if (!NT_SUCCESS(status))
		return load_failed(scene, status, "the sort's workers or scratch couldn't be had", failure);
	return true;
}

bool core_load(CoreScene *scene, const char *name, char error[CORE_ERROR_BYTES])
{
	error[0] = '\0';
	CoreFailure failure;
	if (core_read(scene, name, NULL, &failure) && core_upload(scene, &failure))
		return true;
	snprintf(error, CORE_ERROR_BYTES, "%s loaded: %s: 0x%08X", name, failure.reason, (unsigned)failure.status);
	return false;
}

float core_progress_fraction(const CoreProgress *progress)
{
	const uint32_t file_bytes = __atomic_load_n(&progress->file_bytes, __ATOMIC_ACQUIRE);
	const uint32_t splat_count = __atomic_load_n(&progress->splat_count, __ATOMIC_ACQUIRE);
	const float read = file_bytes ? (float)__atomic_load_n(&progress->bytes_read, __ATOMIC_ACQUIRE) / file_bytes : 0;
	const float expanded =
		splat_count ? (float)__atomic_load_n(&progress->splats_expanded, __ATOMIC_ACQUIRE) / splat_count : 0;
	return 0.5f * read + 0.5f * expanded;
}

bool core_progress_title(const CoreProgress *progress, char *title, size_t bytes)
{
	if (!__atomic_load_n(&progress->titled, __ATOMIC_ACQUIRE))
		return false;
	snprintf(title, bytes, "%s", progress->title);
	return true;
}

void core_start_camera(const CoreScene *scene, Camera *camera)
{
	const float reach = scene_reach(&scene->scene);
	*camera = (Camera){ .fov_y = fov_y, .near = reach * near_share, .far = reach * far_multiple,
		.width = CORE_FRAME_WIDTH, .height = CORE_FRAME_HEIGHT };
	memcpy(camera->eye, scene->scene.start_position, sizeof camera->eye);
	memcpy(camera->target, scene->scene.start_target, sizeof camera->target);
}

uint32_t core_draw(const Core *core, CoreScene *scene, const Camera *camera, const float *constants, bool exact,
	SortTaken *taken)
{
	// The target and the resolve both undo blending and the shaders, so they are set again each frame.
	xsdk_gpu_set_target(CORE_FRAME_WIDTH, CORE_FRAME_HEIGHT);
	uint32_t splats;
	const int32_t buffer = sorter_frame(&scene->sorter, camera, exact, &splats, taken);
	if (!splats || buffer < 0)
		return splats;
	xsdk_gpu_set_shaders(&core->vertex, &core->pixel);
	xsdk_built_shader_set_literals(&splat_vert);
	xsdk_built_shader_set_literals(&splat_frag);
	xsdk_gpu_set_vertex_constants(SPLAT_VERT_PUSH, constants, SPLAT_VERT_PUSH_REGISTERS);
	xsdk_gpu_set_blend(&core->blend);
	xsdk_gpu_set_vertices(0, xsdk_gpu_address(scene->memory), CORNERS_BYTES);
	xsdk_gpu_set_vertices(1, xsdk_gpu_address(scene->buffers[buffer]), splats * DRAW_RECORD_BYTES);
	xsdk_gpu_draw_indexed_instanced(XSDK_PRIMITIVE_TRIANGLE_LIST, &scene->quad_indices, 0, splats);
	// The fence tells the sort when the GPU has finished reading that buffer.
	sorter_drawn(&scene->sorter, xsdk_gpu_fence());
	return splats;
}

void core_chunks(const CoreScene *scene, uint32_t *visible, uint32_t *count)
{
	*visible = scene->sorter.chunks_visible;
	*count = scene->sorter.chunk_count;
}

SortCounts core_unload(CoreScene *scene)
{
	if (!scene->loaded)
		return (SortCounts){ 0 };
	// Every draw from the Scene's buffers was queued before this fence, so once the GPU passes it none reads them.
	bool gpu_done = true;
	if (scene->memory || scene->indices) {
		const NTSTATUS status = xsdk_gpu_wait(xsdk_gpu_fence(), UNLOAD_TIMEOUT_MS);
		if (!NT_SUCCESS(status)) {
			xsdk_log_write("splat: xsdk_gpu_wait before %s's teardown failed, so its GPU memory is kept: 0x%08X",
				scene->name, (unsigned)status);
			gpu_done = false;
		}
	}
	// Then the workers stop, before the records, boxes and buffers they read and write are freed.
	const SortCounts counts = sorter_close(&scene->sorter);
	if (counts.stuck) {
		xsdk_log_write("splat: %s's sort workers are stuck, so its memory is kept: 0x%08X", scene->name,
			(unsigned)STATUS_UNSUCCESSFUL);
		scene->loaded = false;
		scene->stuck = true;
		return counts;
	}
#ifdef VIEWER_BREAK_LEAK
	// Broken on purpose: the Scene's buffers and Draw records are never freed.
	(void)gpu_done;
#else
	if (gpu_done) {
		if (scene->memory)
			xsdk_gpu_free(scene->memory);
		if (scene->indices)
			xsdk_gpu_free(scene->indices);
	}
	free(scene->records);
#endif
	free(scene->boxes);
	free(scene->data);
	// Uncounted even when a stuck GPU keeps its memory: the cap is the Check title's, and a stuck GPU fails its run.
	__atomic_sub_fetch(&memory_in_use, scene->counted_bytes, __ATOMIC_ACQ_REL);
	const bool stuck = !gpu_done;
	memset(scene, 0, sizeof *scene);
	scene->stuck = stuck;
	return counts;
}
