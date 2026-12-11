# 12: Chunk culling and four sort workers

**What to build:** The sort scales across the CPU. Each sort, the visible Chunks are frustum-culled and split between four workers on hardware threads 2–5, which compute keys, run a parallel radix sort and each copy their slice of Draw records in order. The drawing thread stays on hardware thread 0; hardware thread 1 stays idle. `perf:` gains the visible Splat count.

**Blocked by:** 09, 10

**Status:** resolved

- [x] Every Test scene still passes its check run
- [x] A multi-Chunk Test scene with Chunks behind the camera shows a lower visible count in `perf:` than its total
- [x] Sort and copy times with four workers are recorded in this ticket against one worker

Console runs: `docs/console-runs.md` (FTP to Aurora, the user launches the title).

## Comments

**2026-12-11, design.** Agreed with the user: the drawing thread culls the Chunks every frame (microseconds for a
hundred), not the workers, so that it can ask for a sort when the Chunks it sees change as well as when the camera
turns; moving without turning would otherwise never bring new Chunks in. Culling follows the drawing rules' clipping
(`converter/FORMAT.md`): a Splat is drawn only if its centre lies between the planes and inside the frustum widened 1.3
times, so a Chunk whose box of centres lies wholly past one of those planes draws nothing, and culling changes no pixel.
The workers split the visible Splats, not the Chunks, into four equal slices, so that even overlap's 18 Splats in one
Chunk cross all four; the keys' depth range comes from the visible Chunks' boxes. The new `surround` Test scene (512
Splats on a ring round its Start camera, in 8 Chunks of 64) has 4 Chunks wholly behind the camera.

**2026-12-11, console runs.** Build d864494, from `Hdd1/splat/`:

| Run | Result |
|-----|--------|
| overlap check run | 18 of 18 Splats visible; `checks: 58 passed, 0 failed` |
| surround check run (looked around after frame 1) | 256 of 512 Splats visible; `checks: 95 passed, 0 failed`; 230 sorts, none over a drawn buffer or repeated |
| one_splat, grid, stretched, many check runs | 18, 100, 42 and 111 passed, 0 failed |
| surround in free flight | `perf: 256 of 512 Splats visible` facing ahead, 208 to 244 while turning; 889 sorts, 0 vblanks missed |
| `cull` break, surround | 128 of 512 visible; 3 pixels at the frame's sides fail, as the PC predicted (`checks: 92 passed, 3 failed`) |
| `workers` break, overlap | `checks: 25 passed, 33 failed` |

BMX (89,693 Splats in 11 Chunks, an empty `bench.txt`), one worker (`-DVIEWER_SORT_WORKERS=1`) against four:

```
bench: 89693 of 89693 Splats visible, 30.02 s, 1798 frames, 0 vblanks missed; min/median/p99: frame 16.00/16.00/18.00 ms, GPU 4.93/5.83/7.99 ms over 1799 frames, sort 36.93/37.15/37.50 ms, copy 5.88/6.01/7.66 ms over 600 sorts
bench: 89693 of 89693 Splats visible, 30.02 s, 1800 frames, 0 vblanks missed; min/median/p99: frame 15.99/16.00/18.00 ms, GPU 4.94/5.83/8.01 ms over 1801 frames, sort 12.92/13.15/13.65 ms, copy 2.10/2.30/3.00 ms over 1734 sorts
```

Four workers sort 2.8 times as fast (median 37.15 to 13.15 ms) and copy 2.6 times (6.01 to 2.30 ms), so the orbit
took in 1734 sorts instead of 600: a new order almost every frame. One worker matches ticket 13's single-thread sort
(37.23 ms), so the new path costs nothing at one worker. BMX's orbit keeps the whole Scene in view, so culling drops
nothing there; the sort, at 13 ms, is still above the GPU's 6 ms (ticket 14).

**2026-12-11, after review (46d829e).** A semaphore that fails during a sort marks it stuck, and closing leaves what a
thread may still wait on; the cull's slack grows with distance from the origin. On the console, overlap passed
(`checks: 58 passed, 0 failed`) and surround passed with 256 of 512 Splats visible and 121 sorts while turning, none
over a drawn buffer or repeated (`checks: 95 passed, 0 failed`).
