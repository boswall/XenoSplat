# 09: Depth sort, back to front

**What to build:** Splats are drawn back to front whatever the camera does. A sort worker (one thread for now) computes 16-bit view-depth keys, radix-sorts them and copies Draw records in sorted order with `vec_st` into one of two instance buffers, the one no queued draw reads (guarded by a fence), invalidates it and hands it to the drawing thread through an event. It sorts again only when the camera has moved or turned past a small threshold. A new Test scene of overlapping Splats at different depths proves the order. `perf:` gains sort and copy times. Stage 4.

**Blocked by:** 07, 08

**Status:** resolved

- [x] The overlapping-Splats Test scene passes on the console, and fails with the sort reversed
- [x] Flying around the overlapping scene and returning with Start still passes (the order follows the camera)
- [x] While the camera is still, no sort runs (visible in `perf:`)
- [x] No buffer is rewritten while a queued draw may read it

Console runs: `docs/console-runs.md` (FTP to Aurora, the user launches the title).

## Comments

- 2026-12-05, from ticket 04's review: `viewer/main.c`'s `upload()` decodes each Splat straight into the one GPU block
  and keeps no Draw records in CPU memory. The sort needs them on the CPU (or decoded again) to copy them in order into
  two instance buffers, so `upload()` changes here.
- 2026-12-06: built (`ba63332`, review fixes `a8022d7`). `viewer/sort.c`: one worker on hardware thread 2 makes 16-bit
  keys of each Splat's depth along the forward axis over the Scene's depth range, radix-sorts them (two stable byte
  passes, so equal depths keep the file's order, as the Reference renderer does) and copies the Draw records in order
  with `vec_st` into whichever of two instance buffers no queued draw reads, then posts a semaphore. Where this differs
  from the ticket's wording:
  - The drawing thread invalidates the buffer when it takes the sort in: `xsdk_gpu_invalidate` writes ring packets,
    and the GPU layer is the drawing thread's alone.
  - The worker sorts again only once the camera turns past 0.1 degrees, not when it moves: the drawing rules order by
    depth along the forward axis, which moving the eye shifts equally for every Splat.
  - A checked frame waits for its own camera's order.
  - The semaphores are the spec's "event".
  - The Scene limit drops from 2^22 to 2^20 Splats, as the Draw records are now held three times (CPU copy, two
    buffers).
  - Two checks on Back: no buffer rewritten while a queued draw might read it (the worker compares the buffer's last
    fence before and after it writes), and no sort for a forward axis already sorted for.
  - `perf:` gains the sorts taken in and their sort and copy times. Breaks: `sort`, `follow`, `still` and `fence`.
- 2026-12-06, console runs from `Hdd1/splat/`, logs streamed with `net_log.py`:
  - `overlap` check run, good build (`a8022d7`'s code): every stack's centre right on frame 1; the user flew behind the
    stacks (blue on top from there) and pressed Start after 21.9 m and 527 degrees; 695 sorts, none overlapped or
    repeated; `checks: 109 passed, 0 failed`, `exit: status 0`.
  - `sort` (front to back): all six stack centres FAIL, each `183D99` (red under green under blue) where `993D18` is
    expected; `checks: 28 passed, 30 failed`.
  - `follow` (one sort only): `1 sorts`, every logged check passes, and from behind the user saw red on top: only the
    view from behind shows that the order follows the camera, as no check frame looks from another side.
  - `still` (a sort every frame): 1,524 of 1,525 sorts for an axis already sorted for,
    `FAIL: no sort ran for a camera already sorted for`; `checks: 57 passed, 1 failed`.
  - `fence` (one buffer), `many` in free flight while turning: 1,721 of 1,722 sorts overlapped,
    `FAIL: no instance buffer was rewritten while a queued draw might read it`; `checks: 5 passed, 1 failed`.
  - `many` in free flight, good build: still, then turning, then still. `perf:` lines in order: `1 sorts` (the first),
    `0 sorts`, `181 sorts`, `301 sorts`, `92 sorts`, `0 sorts`; a sort of 12,288 Splats 3.83 ms mean 4.05 ms max on the
    worker, the copy 0.42 ms mean 0.47 ms max; 60 fps held, 0 vblanks missed throughout; `checks: 6 passed, 0 failed`.
