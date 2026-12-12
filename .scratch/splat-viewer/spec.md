# Spec: Gaussian splat viewer, first full version

Status: resolved (2026-12-12: all 14 tickets resolved; followed by `.scratch/splat-app/spec.md`)

## Problem Statement

Gaussian splat scenes trained on a PC can't be seen on the Xbox 360. Trainers write little-endian `.ply` files of
hundreds of megabytes, full of view-dependent colour and float data, which a big-endian console with a CPU budget of
a few milliseconds per frame can't read, sort and draw as they are. There is no way to convert a scene for the console,
no title to fly through one, and no way to tell from the PC — which can't see the screen — whether the console drew it
right or how fast.

## Solution

Two pieces, joined by one file format.

- A **converter** on Fedora turns a **Source** (training `.ply` or antimatter15 `.splat`) into a **Scene file**
  (`.xsplat`): big-endian, quantised to about 16 bytes per **Splat**, split into **Chunks**, carrying a **Start
  camera** and a background colour. It also generates **Test scenes** and computes their **Reference renders**.
- A **viewer** title on the console loads one **Scene** per launch and lets the user fly through it with the pad at
  1280×720. CPU workers cull Chunks and depth-sort Splats; the GPU projects each Splat and draws it as an alpha-blended
  Gaussian quad, back to front. The title proves itself through its log: pixel checks against Reference renders, clear
  failures for bad Scene files, periodic `perf:` lines and a repeatable **Benchmark**.

The target is a 100k-Splat Scene at a steady 30 fps.

## User Stories

### Converting

1. As a viewer user, I want to convert a trainer's `.ply` into a Scene file with one command, so that any scene I
   trained can be viewed on the console.
2. As a viewer user, I want to convert an antimatter15 `.splat` too, so that I can use scenes already shared in that
   format.
3. As a viewer user, I want the converter to drop view-dependent colour and keep each Splat's base colour, so that
   Scenes fit the console's memory and frame budget.
4. As a viewer user, I want the converter to undo the trainer's encodings (logit opacity, log scale, SH base colour),
   so that the Scene file holds plain values.
5. As a viewer user, I want every Scene to arrive in one coordinate convention (right-handed, Y up), so that the
   viewer never needs to know where a Source came from.
6. As a viewer user, I want an option to rotate a Source or name its up axis, so that COLMAP-trained scenes that land
   upside down or sideways can be fixed at conversion.
7. As a viewer user, I want the converter to choose a Start camera that looks at the Scene from outside its bounds, so
   that the title opens on something sensible.
8. As a viewer user, I want to choose the background colour at conversion (black by default), so that scenes trained
   on white or black backgrounds look right.
9. As a viewer user, I want to set the Chunk size at conversion, with 8,192 Splats as the default, so that it can be
   tuned without changing the viewer.
10. As a viewer user, I want the converter to report the Splat count, Chunk count, file size and the round trip's PSNR,
    so that I know what I'm about to deploy and what quantisation cost.
11. As a viewer user, I want the converter to fail with a clear message on a Source it can't read (missing properties,
    wrong format), so that I don't deploy a broken Scene file.
12. As a viewer user, I want Scene files of about 16 bytes per Splat, so that a million-Splat Scene is about 16 MB and
    loads quickly over the network and from the drive.

### Test scenes and Reference renders

13. As a developer, I want one command that writes every Test scene as a `.ply` and as a Scene file, so that the
    console's checks exercise the real import path.
14. As a developer, I want Test scenes to be the same bytes on every run, so that their expected pixels never drift.
15. As a developer, I want a Test scene with one round Splat at a known place, so that position, size and colour can be
    checked against hand-worked numbers.
16. As a developer, I want a Test scene with a grid of coloured round Splats, so that projection across the screen is
    checked.
17. As a developer, I want a Test scene with overlapping Splats at different depths, so that a wrong sort shows as wrong
    pixels.
18. As a developer, I want a Test scene with stretched, rotated Splats, so that covariance and rotation are checked.
19. As a developer, I want to compute a Reference render of any Scene file from a given camera, so that the console's
    pixel checks have exact expected values.
20. As a developer, I want the Reference render to apply the same 0.3 px² dilation, ±3σ cutoff, alpha discard and back-
    to-front premultiplied blending as the viewer, so that differences mean bugs, not model mismatch.
21. As a developer, I want the Reference render's output to name its camera and the pixels to check, so that the title
    can run the check without other configuration.

### Viewing

22. As a viewer user, I want the title to load the Scene named in `scene.txt` beside it, so that I can switch Scenes by
    editing one line.
23. As a viewer user, I want the title to load the only `.xsplat` in its folder when there is no `scene.txt`, so that
    the simple case needs no setup.
24. As a viewer user, I want the title to open at the Scene's Start camera, so that I see the Scene immediately.
25. As a viewer user, I want to move with the left stick and look with the right stick, so that flying feels like a
    normal free camera.
26. As a viewer user, I want the triggers to move me down and up, so that I can reach any height.
27. As a viewer user, I want clicking the left stick to toggle fast movement, so that I can cross large Scenes quickly.
28. As a viewer user, I want movement speed scaled to the Scene's size, so that small and large Scenes both feel right.
29. As a viewer user, I want pitch clamped short of straight up and down, and no roll, so that I can't flip the camera.
30. As a viewer user, I want Start to return me to the Start camera, so that I can recover when lost.
31. As a viewer user, I want Back to quit, so that I can return to the dashboard.
32. As a viewer user, I want Splats drawn as smooth anisotropic Gaussians blended back to front, so that the Scene looks
    as it did in the trainer's viewer, apart from view-dependent colour.
33. As a viewer user, I want a 100k-Splat Scene to run at a steady 30 fps at 720p, so that flying is smooth.
34. As a viewer user, I want no sort pop or flicker while the camera is still, so that a still view is stable.
35. As a viewer user, I want a missing or broken Scene file to show a plain error screen that waits for Back, so that I
    know what went wrong instead of a black screen.

### Proving it on the console

36. As a developer, I want every failure while loading (open, read, wrong magic, wrong version, truncated, too large)
    logged as `FAIL:` with its reason and NTSTATUS as `0x%08X`, so that I can diagnose a run from the log alone.
37. As a developer, I want the title, when an expected-pixels file sits beside the Scene file, to draw one frame from
    that file's camera, read back the listed pixels and log `PASS:`/`FAIL:` for each, so that drawing is proved from
    the PC.
38. As a developer, I want each pixel check to log the expected and the actual colour when it fails, so that I can tell
    a small tolerance miss from a wrong draw.
39. As a developer, I want the log to end with `checks: <n> passed, <m> failed` and `exit: status <n>`, so that an
    agent and I can read the result from one place.
40. As a developer, I want a `perf:` line every 5 seconds with the visible Splat count and the frame, sort, copy and GPU
    times, so that I can watch cost while flying.
41. As a developer, I want `bench.txt` beside the title to start a Benchmark: a fixed orbit around the Start camera for
    a set time, then one `bench:` line with min, median and p99 of each timing, so that runs can be compared across
    changes.
42. As a developer, I want the Benchmark to wait for Back at the end, as every run does, so that the title never ends
    on its own while the Guide may be open.
43. As a developer, I want an agent to deploy a build over FTP, ask me to launch it, and read its log over the
    network, so that checking a change takes one launch from me.
44. As a developer, I want the run steps written down in one place (`docs/console-runs.md`), so that any agent can do
    them.

### Building it in stages

45. As a developer, I want the first viewer milestone to be 10k Splats at 60 fps, so that the draw path is proven
    before sorting is optimised.
46. As a developer, I want the sort, copy and draw timed separately from the start, so that stage 6's optimisation
    starts from measurements.

## Implementation Decisions

### Shape

- The CPU culls Chunks and depth-sorts Splats; the GPU projects each Splat (ADR 0002). The viewer copies Draw
  records into draw order each sort; it does not fetch Splats by index from a texture.
- Splats carry a base colour only; spherical harmonics beyond degree 0 are dropped by the converter (ADR 0001).
- The viewer depends on nothing but xsdk; console runs use xsdk's tools (`docs/console-runs.md`).

### Scene file (`.xsplat`), version 1

- Big-endian throughout. A header with magic, format version, Splat count, Chunk count, Chunk size, Start camera
  (position and look-at), background colour and the Scene's bounds; then a Chunk table; then the Splats, grouped by
  Chunk.
- Each Chunk records its bounding box, its first Splat and count, and the range its log-encoded scales cover.
- Each Splat is about 16 bytes: position 3 × u16 relative to its Chunk's box; scale 3 × u8, log-encoded over the
  Chunk's range; rotation as a quaternion in 4 × s8 (or a 32-bit smallest-three encoding, decided by measurement);
  colour and opacity 4 × u8. Bit widths are tuned against the PSNR floor before version 1 is frozen.
- The format is written down as a spec beside the converter. The viewer checks magic, version and sizes and rejects a
  file that doesn't match.
- Chunks are built by sorting Splats by the Morton code of their position and cutting every Chunk-size Splats.

### Converter (Python 3, numpy)

- One CLI with three commands: `convert` (Source → Scene file, with rotation, up-axis, background and Chunk-size
  options), `testscenes` (writes every Test scene as `.ply` and Scene file), and `render` (Scene file + camera →
  expected-pixels file).
- Modules: Source readers (`.ply`, `.splat`) producing an in-memory Scene of float arrays; the coordinate conversion and
  Start camera choice; the Chunk builder and quantiser; the Scene file writer and reader; the Test scene generator; the
  Reference renderer.
- The Reference renderer is a straightforward per-Splat rasteriser in numpy matching the viewer's model: projection of
  the 3D covariance to 2D, 0.3 px² dilation, ±3σ cutoff, discard below alpha 1/255, back-to-front premultiplied
  blending in display space over the background colour, 8-bit output.
- The expected-pixels file is big-endian and holds the camera, the frame size, the tolerance, and a list of pixel
  coordinates with expected colours.

### Viewer (C17, xsdk)

- Loading: read `scene.txt` (a relative path) or else find the only `.xsplat` in the title's folder; read the whole
  Scene file into memory; validate the header; expand every Splat into a 32-byte Draw record: position FLOAT3,
  scale HALF4 (xyz and a spare lane), rotation SHORT4N, colour and opacity UBYTE4N.
- Threads: the drawing thread (pad, camera, every GPU call) on hardware thread 0. Four sort workers on hardware threads
  2–5 split the visible Chunks: frustum-cull Chunks, compute 16-bit view-depth keys, a parallel radix sort, then each
  copies its slice of Draw records in sorted order into the instance buffer with `vec_st`. Hardware thread 1 stays
  idle.
- Buffers: two instance buffers, double-buffered. The sort fills the one no queued draw reads (guarded by a fence),
  invalidates it, and hands it to the drawing thread with an event. The sort runs only when the camera has moved or
  turned past a small threshold; otherwise the last order is drawn again. The order drawn may be one frame older than
  the camera.
- Drawing: one auto-indexed 6-vertex list per Splat with `xsdk_gpu_draw_instanced`, Draw records as a per-instance
  stream. The vertex shader builds the covariance from scale and rotation, projects it to a 2D ellipse, adds 0.3 px² to
  its diagonal, and places the quad's corner at ±3σ. The pixel shader evaluates the Gaussian (a cheap `exp`
  approximation if the compiler's costs too much) and discards alpha below 1/255.
- Frame: 1280×720, one sample, 8888 colour target, cleared to the Scene's background colour; blend ONE,
  ONE_MINUS_SRC_ALPHA in display space; depth test and write off.
- Camera: 60° vertical field of view; near and far planes from the Scene's bounds; yaw and pitch only, pitch clamped
  short of ±90°. Controls as in the user stories.
- Modes chosen by files beside the title: expected-pixels file present → check run; `bench.txt` present → Benchmark;
  otherwise free flight. Every mode ends on Back.
- Timing: CPU sections with the time base, GPU frames with GPU timestamps; a `perf:` line every 5 seconds in free
  flight, one `bench:` line at the end of a Benchmark.

## Testing Decisions

- A good test checks only what a module shows the outside: the files the converter writes and reads, and the lines the
  title logs. No test reaches into Morton ordering, quantiser internals, sort passes or shader code. A wrong sort or a
  wrong projection must show as wrong pixels.
- **Seam 1: the converter's commands, on the PC (pytest).** Tests call the same entry points as `convert`, `testscenes`
  and `render`:
  - a Source converted and read back matches it within each field's quantisation step;
  - a real Source's round trip keeps the PSNR floor, measured by Reference renders before and after quantisation;
  - the file is big-endian at the offsets the format spec gives;
  - each Test scene is byte-identical across runs;
  - the Reference render of the one-Splat Test scene matches hand-worked pixels;
  - a bad Source fails with a clear message.
- **Seam 2: the title's log, on the console.**
  - Check run: for each Test scene, the title draws one frame from the expected-pixels file's camera and logs a
    `PASS:`/`FAIL:` per pixel within ±4/255 per channel.
  - Load failures: deliberately broken Scene files (wrong magic, wrong version, truncated) each produce their `FAIL:`
    with status, and the title shows the error screen rather than crashing.
  - Benchmark: a run with `bench.txt` produces one well-formed `bench:` line. Timings aren't pass/fail.
  - Each check is built broken once (for example a reversed sort, a missing dilation) and seen to fail.
- Prior art: xsdk's samples and `xsdk_test` prove drawing by reading back pixels of a resolved frame and logging
  `PASS:`/`FAIL:`; the console log format is xsdk's. The converter has no prior art in this repo yet.

## Out of Scope

- LOD and streaming. Version 1 has Chunks and a format version so that both can be added; 250k+ Scenes wait for them.
- View-dependent colour (spherical harmonics beyond degree 0).
- MSAA.
- Fetching Splats by sorted id from a vertex texture (kept as a stage 6 option).
- An in-title scene menu.
- `.spz`, `.ksplat` and other Source formats.
- Sorting or drawing on Xenia; the console is the only target.

## Further Notes

- Console runs use xsdk's tools and FTP, launched by the user (`docs/console-runs.md`). Hands-off launching was
  dropped on 2026-12-04: the lab detour cost more than the launch it saved.
- Stages in `AGENTS.md` still apply. This spec covers stages 1–5 and lays the measurements for stage 6. The 10k-at-60
  fps milestone comes before the sort is optimised.
- Optimisation in stage 6 uses AltiVec (`vec_*`); VMX128's own instructions aren't reachable from GCC.
- Open measurements, settled by tickets rather than here: the quaternion encoding, the Scene file's final bit widths,
  the PSNR floor, the cost of the pixel shader's `exp`, the camera-movement threshold for re-sorting, and the
  Benchmark's orbit and length.
