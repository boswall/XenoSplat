# 12: Chunk culling and four sort workers

**What to build:** The sort scales across the CPU. Each sort, the visible Chunks are frustum-culled and split between four workers on hardware threads 2–5, which compute keys, run a parallel radix sort and each copy their slice of Draw records in order. The drawing thread stays on hardware thread 0; hardware thread 1 stays idle. `perf:` gains the visible Splat count.

**Blocked by:** 09, 10

**Status:** open

- [ ] Every Test scene still passes its check run
- [ ] A multi-Chunk Test scene with Chunks behind the camera shows a lower visible count in `perf:` than its total
- [ ] Sort and copy times with four workers are recorded in this ticket against one worker

Console runs go over FTP with the user launching the title until `../lab/.scratch/deploy-launch-log/issues/01-deploy-launch-collect-log.md` makes them hands-off; it is not a blocker.
