# 13: Benchmark

**What to build:** A `bench.txt` beside the title starts a Benchmark: the camera flies a fixed orbit around the Start camera for a set time, then the title logs one `bench:` line with the visible Splat count and min, median and p99 of frame, sort, copy and GPU time, and waits for Back.

**Blocked by:** 08, 09

**Status:** resolved

- [x] Two Benchmarks of the same Scene give `bench:` lines whose medians agree within a few percent
- [x] The `bench:` line's format is documented in `docs/console-runs.md`
- [x] The title still ends only on Back

Console runs: `docs/console-runs.md` (FTP to Aurora, the user launches the title).

## Comments

**2026-12-11, console runs.** Build 9a50f8f, BMX (89,693 Splats in 11 Chunks, from `assets/sources/BMX Bicycle`), an
empty `bench.txt` (30 s), from `Hdd1/splat/`. Two runs, each ending on Back with `checks: 6 passed, 0 failed`:

```
bench: 89693 of 89693 Splats visible, 30.02 s, 1798 frames, 0 vblanks missed; min/median/p99: frame 16.00/16.00/18.00 ms, GPU 4.93/5.83/8.00 ms over 1799 frames, sort 36.99/37.23/37.48 ms, copy 6.03/6.17/7.87 ms over 600 sorts
bench: 89693 of 89693 Splats visible, 30.02 s, 1798 frames, 0 vblanks missed; min/median/p99: frame 16.00/16.00/18.00 ms, GPU 4.93/5.84/8.01 ms over 1799 frames, sort 36.97/37.24/37.47 ms, copy 6.03/6.16/7.86 ms over 600 sorts
```

Every median agrees within 0.2%. The eye turned 360.000 degrees and ended 1.7e-7 of its distance from the Start
camera's; the right axis never leaned. Frame times are whole milliseconds because `xsdk_present_begin` sleeps 1 ms at a
time while it waits for the vblank (noted in `docs/console-runs.md`).

The `bench` break (half an orbit) turned 180.000 degrees, ended 1.89 of its distance away, and failed "the Benchmark
flew its whole orbit, back to the Start camera": `checks: 5 passed, 1 failed`, `exit: status 1`.

**2026-12-11, after review (3d5b3fa).** A check run reads `bench.txt` only once it knows it isn't a Benchmark, and a
Benchmark whose timing can't start fails a check. On the console, overlap with its `.pixels` and an empty `bench.txt`
beside it logged "bench.txt is ignored: a check run isn't a Benchmark" and `checks: 58 passed, 0 failed`.
