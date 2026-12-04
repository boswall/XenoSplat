# 13: Benchmark

**What to build:** A `bench.txt` beside the title starts a Benchmark: the camera flies a fixed orbit around the Start camera for a set time, then the title logs one `bench:` line with the visible Splat count and min, median and p99 of frame, sort, copy and GPU time, and waits for Back.

**Blocked by:** 08, 09

**Status:** open

- [ ] Two Benchmarks of the same Scene give `bench:` lines whose medians agree within a few percent
- [ ] The `bench:` line's format is documented where the lab's tools will find it
- [ ] The title still ends only on Back

Console runs go over FTP with the user launching the title until `../lab/.scratch/deploy-launch-log/issues/01-deploy-launch-collect-log.md` makes them hands-off; it is not a blocker.
