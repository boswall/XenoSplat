# 14: A real 100k Scene at 30 fps

**What to build:** The target: a real converted Scene of about 100k Splats holds 30 fps at 720p on the console. Tune using the Benchmark: the pixel shader's `exp` (a polynomial if the compiler's costs too much), the re-sort threshold, the Chunk size, and the sort and copy paths. Record what each change bought.

**Blocked by:** 11, 12, 13

**Status:** resolved

- [x] A real ~100k-Splat Scene's Benchmark shows a median frame time ≤ 33.3 ms and a p99 that holds 30 fps
- [x] Each tuning step's before/after `bench:` lines are recorded in this ticket
- [x] Every Test scene still passes its check run after tuning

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

- 2026-12-11, the target and the tuning. All Benchmarks: an empty `bench.txt` (30 s), from `Hdd1/splat/`, four sort
  workers.

  **The target was met before tuning.** BMX Bicycle (89,693 Splats, a real Scene, the orbit's close pass included)
  held 60 fps on ticket 12's build (d864494): frame 16.00/16.00/18.00 ms, 0 vblanks missed. The user chose to tune for
  headroom on R2D2 (321,576 Splats, 40 Chunks), the stress case, one knob at a time:

  ```
  baseline 9c33cff:   bench: 321576 of 321576 Splats visible, 30.06 s, 701 frames, 1097 vblanks missed; min/median/p99: frame 32.00/34.00/68.00 ms, GPU 24.12/30.19/53.02 ms over 702 frames, sort 50.01/50.49/50.88 ms, copy 11.30/11.96/13.21 ms over 392 sorts
  1 indexed quads:    bench: 321576 of 321576 Splats visible, 30.09 s, 740 frames, 1060 vblanks missed; min/median/p99: frame 32.00/34.00/50.01 ms, GPU 22.61/29.17/49.40 ms over 741 frames, sort 50.05/50.44/50.91 ms, copy 11.32/11.98/13.12 ms over 373 sorts
  2 quads to 1/255:   bench: 321576 of 321576 Splats visible, 30.07 s, 764 frames, 1036 vblanks missed; min/median/p99: frame 32.00/34.00/50.01 ms, GPU 20.11/26.44/44.16 ms over 765 frames, sort 50.06/50.45/50.96 ms, copy 11.31/11.95/13.12 ms over 382 sorts
  3 threshold 1 deg:  bench: 321576 of 321576 Splats visible, 30.05 s, 764 frames, 1035 vblanks missed; min/median/p99: frame 32.00/34.00/50.01 ms, GPU 20.13/26.50/44.16 ms over 765 frames, sort 50.03/50.44/50.94 ms, copy 11.34/11.99/13.19 ms over 299 sorts
  4 sort and copy:    bench: 321576 of 321576 Splats visible, 30.07 s, 765 frames, 1036 vblanks missed; min/median/p99: frame 31.99/34.00/50.00 ms, GPU 20.11/26.43/44.15 ms over 766 frames, sort 28.21/28.47/29.04 ms, copy 8.18/8.82/9.55 ms over 518 sorts
  ```

  1. **Indexed quads (fee28ad):** each Splat 4 corners drawn from repeated indices (`xsdk_gpu_draw_indexed_instanced`)
     instead of 6 auto-indexed vertices, so the GPU's vertex reuse shades a corner once. GPU median 30.19 to 29.17 ms
     (-3%), p99 53.0 to 49.4; the frame's p99 68 to 50 ms. Vertex work is a small share of R2D2's GPU time.
  2. **Quads fitted to 1/255 (e1c588c):** the pixel shader discards alpha under 1/255, which opacity * exp(-d^2 / 2)
     reaches at sqrt(2 ln(255 opacity)) standard deviations, so the quad reaches no further than that (nor than 3):
     the same pixels drawn, fewer shaded. GPU median 29.17 to 26.44 ms (-9%), p99 49.4 to 44.2: fill is the larger
     share, most of all close in.
  3. **Re-sort threshold, 0.1 to 1 degree (not kept):** 22% fewer sorts and no change in GPU or frame time (26.50 ms),
     so the workers' memory traffic doesn't hold the GPU back; the threshold only trades how fresh the order is.
     Back to 0.1 degree.
  4. **Sort and copy paths (25bc976):** keys four at a time in AltiVec, carried beside their indices so each pass
     reads in order, a run of one digit kept in a register (on the in-order core, a float made an integer and a count
     read back after its store both stall on a load-hit-store), and the copy prefetching 8 records ahead. Sort median
     50.45 to 28.47 ms (-44%), copy 11.95 to 8.82 (-26%); 518 sorts in the orbit instead of 382.
  - **The pixel shader's `exp` (not changed):** xsc compiles `exp` to the scalar pipe's `kExp` and a multiply
    (`xenos-toolchain/docs/xsc.md`), fewer instructions than any polynomial would take.
  - **Chunk size (not changed):** on R2D2's orbit, simulated on the PC, every Splat's centre is in view but at the
    close pass, where 13% are out; Chunks of 1,024 would still keep 316,456 of the 321,576, against all of them at
    8,192. Smaller Chunks would help a camera inside a Scene, not this orbit.

  Across the four, R2D2's GPU median fell 30.19 to 26.43 ms (-12%) and p99 53.0 to 44.2 (-17%), and its sort 50.5 to
  28.5 ms. It still locks to every second vblank, every third on the close pass (median 34 ms, p99 50): R2D2 is three
  and a half times the target and the GPU is its limit. BMX before tuning (ticket 12's build, d864494) and on the
  tuned build (25bc976):

  ```
  bench: 89693 of 89693 Splats visible, 30.02 s, 1800 frames, 0 vblanks missed; min/median/p99: frame 15.99/16.00/18.00 ms, GPU 4.94/5.83/8.01 ms over 1801 frames, sort 12.92/13.15/13.65 ms, copy 2.10/2.30/3.00 ms over 1734 sorts
  bench: 89693 of 89693 Splats visible, 30.04 s, 1802 frames, 0 vblanks missed; min/median/p99: frame 16.00/16.00/18.00 ms, GPU 4.06/5.17/7.80 ms over 1803 frames, sort 6.61/6.76/7.18 ms, copy 1.58/1.76/3.35 ms over 1801 sorts
  ```

  60 fps held, GPU median 5.83 to 5.17 ms, and a new order every frame (sort 13.15 to 6.76 ms). Every Test scene's
  check run passed on 25bc976: overlap 58, surround 95 (256 of 512 visible), one_splat 18, grid 100, stretched 42,
  many 111, none failed; the `sort` break, whose keys moved into the new code, failed overlap (`checks: 28 passed, 30
  failed`).

  Found on the way: Laundry Room (192,191 Splats) converts with a Start camera that sees nothing (PSNR inf), as stray
  Splats far out stretch its bounds. A Start camera that ignores outliers would make interior Scenes usable.

- 2026-12-11, after review (cd4b77c). No Test scene had a Splat faint enough for step 2's fitted quads to reach short
  of 3 standard deviations (every opacity was 0.6 or more), so no check could see them. The new `faint` Test scene
  (seven round white Splats, opacities 0.02 to 0.9) checks each Splat's centre and the pixels 0.6 of the way to its
  1/255 reach; the `reach` break draws each quad half way. On the console, faint passed on cd4b77c (`checks: 29 passed,
  0 failed`) and failed on the break, every pixel past half a faint Splat's reach black (`checks: 18 passed, 11
  failed`).
