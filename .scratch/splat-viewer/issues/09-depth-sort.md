# 09: Depth sort, back to front

**What to build:** Splats are drawn back to front whatever the camera does. A sort worker (one thread for now) computes 16-bit view-depth keys, radix-sorts them and copies Draw records in sorted order with `vec_st` into one of two instance buffers, the one no queued draw reads (guarded by a fence), invalidates it and hands it to the drawing thread through an event. It sorts again only when the camera has moved or turned past a small threshold. A new Test scene of overlapping Splats at different depths proves the order. `perf:` gains sort and copy times. Stage 4.

**Blocked by:** 07, 08

**Status:** open

- [ ] The overlapping-Splats Test scene passes on the console, and fails with the sort reversed
- [ ] Flying around the overlapping scene and returning with Start still passes (the order follows the camera)
- [ ] While the camera is still, no sort runs (visible in `perf:`)
- [ ] No buffer is rewritten while a queued draw may read it

Console runs go over FTP with the user launching the title until `../lab/.scratch/deploy-launch-log/issues/01-deploy-launch-collect-log.md` makes them hands-off; it is not a blocker.
