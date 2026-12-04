# 07: Many Splats, instanced, timed

**What to build:** The title draws every Draw record as an instance of an auto-indexed 6-vertex list with `xsdk_gpu_draw_instanced`, Draw records as a per-instance stream, past the 65,535-vertex piece limit. A generated 10k-Splat Test scene runs in free flight (a still camera is enough here) and the title logs a `perf:` line every 5 seconds with the Splat count, frame time and GPU time (from GPU timestamps). Stage 3; target 10k Splats at 60 fps.

**Blocked by:** 04

**Status:** open

- [ ] The earlier Test scenes still pass their check runs through the instanced path
- [ ] A Test scene with more than 10,922 Splats (more than one piece) passes a check run
- [ ] On the console, the 10k-Splat scene holds 60 fps per its `perf:` lines; the figures are recorded in this ticket

Console runs go over FTP with the user launching the title until `../lab/.scratch/deploy-launch-log/issues/01-deploy-launch-collect-log.md` makes them hands-off; it is not a blocker.
