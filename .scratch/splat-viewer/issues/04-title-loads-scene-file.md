# 04: Title loads a Scene file and passes the check run

**What to build:** The first end-to-end slice: a Test scene converted on the PC is drawn right on the console. The title finds its Scene through `scene.txt` (a relative path) or else the only `.xsplat` beside it, reads the whole file, validates magic, version and sizes, and expands each Splat into a 32-byte Draw record (position FLOAT3, scale HALF4, rotation SHORT4N, colour and opacity UBYTE4N). The vertex shader builds the covariance from scale and rotation, projects it to a 2D ellipse, adds the 0.3 px² dilation and places the quad's corners at ±3σ (ADR 0002). With an expected-pixels file beside the Scene file, the title draws one frame from that file's camera and logs `PASS:`/`FAIL:` per pixel, with expected and actual colour on failure.

**Blocked by:** 01, 02, 03

**Status:** resolved

- [x] The one-Splat Test scene passes its check run on the console
- [x] The check run was seen to fail with the projection deliberately wrong (the dilation can't be seen here: see Comments)
- [x] Both ways of naming the Scene (`scene.txt`, the only `.xsplat`) are exercised on the console
- [x] Every call that can fail logs its name and NTSTATUS as `0x%08X`

Console runs: `docs/console-runs.md` (FTP to Aurora, the user launches the title).

## Comments

- 2026-12-04, from ticket 03: for the one-Splat scene, a missing 0.3 px² dilation or ±3σ cutoff moves no pixel past
  ±4/255 (`converter/FORMAT.md`, "Drawing rules"), so neither makes a usable broken build here. Break something
  visible instead (Jacobian sign, a scale off by 2, colour order); the dilation becomes checkable with ticket 06's
  thin Splats.
- 2026-12-05: built. `viewer/` gained `files.c` (the kernel's file calls, each failure logged with its NTSTATUS),
  `scene.c` (checks and Draw records), `pixels.c` (the expected-pixels file) and `camera.c` (the vertex shader's
  constants). Draw records go in stream 1 at the instance's rate, the quad's corners in stream 0, in one
  `xsdk_gpu_draw_instanced`; `splat.vert` reads `gl_InstanceIndex` only so that xsc compiles it instanced, since
  `xsdk_add_shaders` has no switch for it. Before the console, a numpy port of `splat.vert`'s maths matched
  `splatconv`'s renderer to 1e-13 over 300 random Splats and cameras. Splats are drawn in file order until ticket 09.
- 2026-12-05, console runs from `Hdd1/splat/`, logs streamed with `net_log.py`:
  - `scene.txt` naming `one_splat.xsplat`: `checks: 14 passed, 0 failed`, `exit: status 0`; all 11 pixels within ±4.
  - no `scene.txt`, the only `.xsplat` found: `checks: 13 passed, 0 failed`, `exit: status 0`.
  - `-DVIEWER_BREAK=ON` (focal length ×1.25): both 2σ edge pixels failed holding `391D0E` against `1C0E07`, which
    is what a σ of 39 px instead of 31.2 predicts (alpha 0.226); `checks: 11 passed, 2 failed`, `exit: status 1`.
  - The dilation item was met by the projection break instead: without the dilation no pixel of this scene moves
    past ±4/255 (ticket 03). Ticket 06's thin Splats are where a missing dilation can fail.
- 2026-12-05, review fixes: each shader call names itself when it fails; a file too large or short logs its NTSTATUS;
  `ExpectedPixels` holds a `Camera`; the file formats' sizes and offsets are named in `scene.h`/`pixels.h`, with the
  big-endian reads shared in `bytes.h`. Re-run on the console with `scene.txt`: `checks: 14 passed, 0 failed`,
  `exit: status 0`. Notes for later went on tickets 09 (no CPU copy of the Draw records yet) and 10 (scales below a
  half's smallest normal become 0).
