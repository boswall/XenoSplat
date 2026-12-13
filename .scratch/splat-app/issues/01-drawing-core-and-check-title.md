# 01: Split the drawing core out; the current title becomes the Check title

**What to build:** Prefactor for the Viewer. Everything that loads a Scene, runs the sort workers, draws a frame and
tears a Scene down moves into a part shared by two titles, with its own interface, so the Viewer can be built on it
without the checks. Teardown waits on the Scene's fences, stops the sort workers, then frees, and is safe to run
again and again, so that a later ticket can swap one Scene for another. The current title (`splat_experiment`)
becomes the **Check title**, `splat_check.xex`, deployed to the `tests` folder of the install folder, and keeps every
check, the Benchmark (`bench.txt`) and every `VIEWER_BREAK` break. Console-run docs and the deploy step take the
install folder from `X360_SPLAT_DIR` (the Check title goes to `$X360_SPLAT_DIR/tests`). No behaviour a user sees
changes.

Spec: `.scratch/splat-app/spec.md` ("Shape", "Check title", "Docs and scripts").

**Blocked by:** None (can start immediately)

**Status:** resolved

**Label:** ready-for-agent

- [x] The drawing core builds as a part of its own; the Check title is built from it and holds every check, the
      Benchmark and the breaks
- [x] Tearing a Scene down and loading it again within one run draws the same pixels (a check)
- [x] Every Test scene's check run and every broken Scene file check passes on the console from
      `$X360_SPLAT_DIR/tests`, and a Benchmark logs one well-formed `bench:` line
- [x] One break (e.g. `sort`) is built and seen to fail on the console after the move
- [x] `docs/console-runs.md` uses `X360_SPLAT_DIR`; nothing names a fixed install folder

Console runs: `docs/console-runs.md` (FTP to Aurora, the user launches the title).

## Comments

### 2026-12-13: resolved on the console

Built as 750ada6 with 91757c1's fixes (labelled `750ada6+`), run from `Hdd1/Games/XenoSplat/tests` (`X360_SPLAT_DIR`),
logs streamed over UDP.

- `viewer/core.h` is the drawing core (`splat_core`): `core_load`, `core_start_camera`, `core_draw`, `core_unload`.
  `core_unload` waits on a fence after the Scene's last draws, stops the sort workers, then frees; it's a no-op on a
  CoreScene that holds none, and keeps whatever a stuck GPU or worker may still read.
- The Check title (`viewer/check/`, `splat_check.xex`) tears each check run's Scene down twice before frame 2, loads it
  again and checks the same pixels (`PASS: after loading again, ...`).

| Run              | checks              | exit | Notes                                                      |
|------------------|---------------------|------|------------------------------------------------------------|
| one_splat        | 31 passed, 0 failed | 0    | 11 pixels, again after the reload                          |
| stretched        | 79 passed, 0 failed | 0    | 35 pixels each time                                        |
| overlap          | 111 passed, 0 failed| 0    | 51                                                         |
| grid             | 195 passed, 0 failed| 0    | 93                                                         |
| many             | 217 passed, 0 failed| 0    | 104                                                        |
| surround         | 185 passed, 0 failed| 0    | 88                                                         |
| faint            | 53 passed, 0 failed | 0    | 22                                                         |
| broken_magic     | 2 passed, 1 failed  | 1    | wrong magic, `0xC0000102`; error screen drawn              |
| broken_version   | 2 passed, 1 failed  | 1    | version 2, expected 1; error screen drawn                  |
| broken_truncated | 2 passed, 1 failed  | 1    | 136 bytes, the header says 144; error screen drawn         |
| broken_sizes     | 2 passed, 1 failed  | 1    | 144 bytes, the header says 160; error screen drawn         |
| Benchmark, BMX   | 7 passed, 0 failed  | 0    | see below                                                  |
| break `reload`   | 28 passed, 3 failed | 1    | one_splat: the 3 Splat pixels fail after loading again     |
| break `sort`     | 51 passed, 60 failed| 1    | overlap: 30 pixels fail on frame 1, 30 after loading again |

BMX Bicycle (converted again from its `.splat`, 89,693 Splats), 30 s:

```
bench: 89693 of 89693 Splats visible, 30.02 s, 1801 frames, 0 vblanks missed; min/median/p99: frame 16.00/16.00/18.00 ms, GPU 4.07/5.18/7.78 ms over 1802 frames, sort 6.62/6.72/7.13 ms, copy 1.61/1.80/2.46 ms over 1800 sorts
```

Still 60 fps.

