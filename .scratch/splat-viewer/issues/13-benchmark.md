# 13: Benchmark

**What to build:** A `bench.txt` beside the title starts a Benchmark: the camera flies a fixed orbit around the Start camera for a set time, then the title logs one `bench:` line with the visible Splat count and min, median and p99 of frame, sort, copy and GPU time, and waits for Back.

**Blocked by:** 08, 09

**Status:** claimed

- [ ] Two Benchmarks of the same Scene give `bench:` lines whose medians agree within a few percent
- [ ] The `bench:` line's format is documented in `docs/console-runs.md`
- [ ] The title still ends only on Back

Console runs: `docs/console-runs.md` (FTP to Aurora, the user launches the title).
