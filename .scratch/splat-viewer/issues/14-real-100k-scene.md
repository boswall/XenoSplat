# 14: A real 100k Scene at 30 fps

**What to build:** The target: a real converted Scene of about 100k Splats holds 30 fps at 720p on the console. Tune using the Benchmark: the pixel shader's `exp` (a polynomial if the compiler's costs too much), the re-sort threshold, the Chunk size, and the sort and copy paths. Record what each change bought.

**Blocked by:** 11, 12, 13

**Status:** open

- [ ] A real ~100k-Splat Scene's Benchmark shows a median frame time ≤ 33.3 ms and a p99 that holds 30 fps
- [ ] Each tuning step's before/after `bench:` lines are recorded in this ticket
- [ ] Every Test scene still passes its check run after tuning

Console runs go over FTP with the user launching the title until `../lab/.scratch/deploy-launch-log/issues/01-deploy-launch-collect-log.md` makes them hands-off; it is not a blocker.
