# 07: Many Splats, instanced, timed

**What to build:** The title draws every Draw record as an instance of an auto-indexed 6-vertex list with `xsdk_gpu_draw_instanced`, Draw records as a per-instance stream, past the 65,535-vertex piece limit. A generated 10k-Splat Test scene runs in free flight (a still camera is enough here) and the title logs a `perf:` line every 5 seconds with the Splat count, frame time and GPU time (from GPU timestamps). Stage 3; target 10k Splats at 60 fps.

**Blocked by:** 04

**Status:** resolved

- [x] The earlier Test scenes still pass their check runs through the instanced path
- [x] A Test scene with more than 10,922 Splats (more than one piece) passes a check run
- [x] On the console, the 10k-Splat scene holds 60 fps per its `perf:` lines; the figures are recorded in this ticket

Console runs: `docs/console-runs.md` (FTP to Aurora, the user launches the title).

## Comments

- 2026-12-06: built. The instanced draw itself came with ticket 04; `xsdk_gpu_draw_instanced` splits it into pieces of
  10,922 quads. `testscenes` writes `many`: 12,288 small round Splats (σ ≈ 1.9 px) in 128 × 96 filling the frame, two
  Chunks, all on z = 0 so that file order is already back to front until ticket 09's sort. Its test checks centre
  pixels, some past the first piece, against a hand-worked projection. `viewer/perf.c` times free flight: frame time
  from one `xsdk_present_begin` to the next, GPU time from the GPU's clock (idle before the draws, idle after the
  resolve) read back behind a fence four frames later, and the vblanks missed, in a `perf:` line every 5 s.
- 2026-12-06, console runs from `Hdd1/splat/`, build `8a1983c`, logs streamed with `net_log.py`:
  - `many` check run: `12288 Splats in 2 Chunks`, 104 pixels, `checks: 107 passed, 0 failed`, `exit: status 0`.
  - `stretched` again on this build: `checks: 38 passed, 0 failed` (and `grid` 96 of 96 on `2a7ea0c` this afternoon,
    the same instanced path).
  - `many` in free flight, still, 45 s: nine `perf:` lines alike, e.g.
    `perf: 12288 Splats, 301 frames in 5.02 s, frame 16.66 ms mean 18.00 ms max, GPU 1.64 ms mean 1.65 ms max over
    301 frames, 0 vblanks missed`. 60 fps held: no vblank missed in 2,709 frames; the GPU used about a tenth of the
    frame. The 18 ms max is present_begin waking late once a period, without a missed vblank.
  - What this proves: instancing and the vertex path at 12k Splats. Not fill rate: these Splats are small and barely
    overlap (about 1.7M fragments a frame), where a real Scene's are bigger and overlap deeply. Ticket 14 meets that.
