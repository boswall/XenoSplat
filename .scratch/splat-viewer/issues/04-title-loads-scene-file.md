# 04: Title loads a Scene file and passes the check run

**What to build:** The first end-to-end slice: a Test scene converted on the PC is drawn right on the console. The title finds its Scene through `scene.txt` (a relative path) or else the only `.xsplat` beside it, reads the whole file, validates magic, version and sizes, and expands each Splat into a 32-byte Draw record (position FLOAT3, scale HALF4, rotation SHORT4N, colour and opacity UBYTE4N). The vertex shader builds the covariance from scale and rotation, projects it to a 2D ellipse, adds the 0.3 px² dilation and places the quad's corners at ±3σ (ADR 0002). With an expected-pixels file beside the Scene file, the title draws one frame from that file's camera and logs `PASS:`/`FAIL:` per pixel, with expected and actual colour on failure.

**Blocked by:** 01, 02, 03

**Status:** open

- [ ] The one-Splat Test scene passes its check run on the console
- [ ] The check run was seen to fail with the dilation removed and with the projection deliberately wrong
- [ ] Both ways of naming the Scene (`scene.txt`, the only `.xsplat`) are exercised on the console
- [ ] Every call that can fail logs its name and NTSTATUS as `0x%08X`

Console runs: `docs/console-runs.md` (FTP to Aurora, the user launches the title).

## Comments

- 2026-12-04, from ticket 03: for the one-Splat scene, a missing 0.3 px² dilation or ±3σ cutoff moves no pixel past
  ±4/255 (`converter/FORMAT.md`, "Drawing rules"), so neither makes a usable broken build here. Break something
  visible instead (Jacobian sign, a scale off by 2, colour order); the dilation becomes checkable with ticket 06's
  thin Splats.
