# 09: Depth sort, back to front

**What to build:** Splats are drawn back to front whatever the camera does. A sort worker (one thread for now) computes 16-bit view-depth keys, radix-sorts them and copies Draw records in sorted order with `vec_st` into one of two instance buffers, the one no queued draw reads (guarded by a fence), invalidates it and hands it to the drawing thread through an event. It sorts again only when the camera has moved or turned past a small threshold. A new Test scene of overlapping Splats at different depths proves the order. `perf:` gains sort and copy times. Stage 4.

**Blocked by:** 07, 08

**Status:** claimed

- [ ] The overlapping-Splats Test scene passes on the console, and fails with the sort reversed
- [ ] Flying around the overlapping scene and returning with Start still passes (the order follows the camera)
- [ ] While the camera is still, no sort runs (visible in `perf:`)
- [ ] No buffer is rewritten while a queued draw may read it

Console runs: `docs/console-runs.md` (FTP to Aurora, the user launches the title).

## Comments

- 2026-12-05, from ticket 04's review: `viewer/main.c`'s `upload()` decodes each Splat straight into the one GPU block
  and keeps no Draw records in CPU memory. The sort needs them on the CPU (or decoded again) to copy them in order into
  two instance buffers, so `upload()` changes here.
