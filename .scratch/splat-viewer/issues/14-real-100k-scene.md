# 14: A real 100k Scene at 30 fps

**What to build:** The target: a real converted Scene of about 100k Splats holds 30 fps at 720p on the console. Tune using the Benchmark: the pixel shader's `exp` (a polynomial if the compiler's costs too much), the re-sort threshold, the Chunk size, and the sort and copy paths. Record what each change bought.

**Blocked by:** 11, 12, 13

**Status:** claimed

- [ ] A real ~100k-Splat Scene's Benchmark shows a median frame time ≤ 33.3 ms and a p99 that holds 30 fps
- [ ] Each tuning step's before/after `bench:` lines are recorded in this ticket
- [ ] Every Test scene still passes its check run after tuning

Console runs: `docs/console-runs.md` (FTP to Aurora, the user launches the title).

## Comments

- 2026-12-09, baseline before any of 11–13: three real Sources converted with defaults and flown in free flight on the
  console from `Hdd1/splat/` (build `0907e70`: one sort worker, no Chunk culling, every Splat drawn every frame). Each
  run logged `checks: 6 passed, 0 failed` and `exit: status 0`. Free flight, not a Benchmark, so the paths flown differ
  and these aren't comparable to `bench:` lines. Per run, the range of the 5-second `perf:` periods (the first period
  left out, as it holds the load):

  | Source             | Splats  | Chunks | Frame mean     | vblanks missed | GPU mean (max)      | Sort + copy  | Sorts a second |
  |--------------------|---------|--------|----------------|----------------|---------------------|--------------|----------------|
  | Unicorn Toy Figure | 31,435  | 4      | 16.7–28.5 ms   | 0–125 a period | 5.0–19.8 (32) ms    | 12 + 1.8 ms  | up to 60       |
  | BMX Bicycle        | 89,693  | 11     | 16.7 ms        | 0              | 5.1–11.3 (13.8) ms  | 37 + 7 ms    | up to 20       |
  | R2D2               | 321,576 | 40     | 33.3–38.7 ms   | 151–172 a period | 25.4–32.3 (92) ms | 145 + 27 ms  | 3–5            |

  - **BMX Bicycle (~90k) already holds 60 fps** in free flight, with every period at 16.7 ms and no vblank missed.
    Its GPU never passed 13.8 ms, but its flight may never have come close in (28 m flown at 1.22 m/s). The
    Benchmark should include a close pass.
  - **At R2D2's size the GPU is the limit.** It takes about 25 ms even at the Start view, so the frame locks to every
    second vblank (33.3 ms). Across the runs the GPU time grows about linearly with the Splat count (about
    0.06–0.08 µs a Splat at a distance), so per-Splat vertex work, not fill, looks like the cost. Chunk culling
    (ticket 12) and LOD would cut it; the pixel shader's `exp` only matters close in.
  - **Fill does matter close in.** The Unicorn's slow periods (up to 125 vblanks missed) and R2D2's worst frames
    (84 and 100 ms) came with GPU maxima of 20–32 and 60–92 ms, most likely with the camera close and the Splats
    filling the screen.
  - **The sort lags the camera without showing.** One sort plus its copy takes about 0.47 µs a Splat on the one
    worker (12 + 1.8 ms at 31k, 37 + 7 at 90k, 145 + 27 at 322k), so R2D2's order is renewed only 3–5 times a second.
    The user flew fast and saw no popping in any of the three. They noticed only R2D2's lower frame rate. A lagging
    sort may matter less than expected; ticket 12's four workers still cut the lag.
  - Load: the first frame took 66 ms (BMX) and 199 ms (R2D2) after the Scene was read.
  - Logs (gitignored): `net_log/20261209-221032-192.168.0.16.log` (Unicorn), `net_log/20261209-221648-192.168.0.16.log`
    (BMX), `net_log/20261209-222128-192.168.0.16.log` (R2D2).
