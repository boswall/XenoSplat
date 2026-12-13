# 07: Stats overlay and settings.txt

**What to build:** Back while flying cycles the **Stats overlay**: off, frame rate (one line in a corner), everything
(frame, GPU, sort and copy times as median and 99th percentile over the last few seconds; vblanks missed; Splats
visible out of the total; Chunks drawn; sorts a second; the camera's position; memory in use; the build), drawn at
the font's own size inside the middle 90% of the frame. The level is written to `settings.txt` beside the Viewer
(`overlay: off|fps|all`) only when it changes, and read at start; a missing, unreadable or unknown value means off,
without an error. The Viewer's log has no periodic lines.

Spec: `.scratch/splat-app/spec.md` ("Viewer screens", stories 35–39).

**Blocked by:** 03

**Status:** resolved

**Label:** ready-for-agent

- [x] Scripted: each Back steps the level; frame rate and everything draw text in their corner, and off draws none
      there
- [x] Scripted: changing the level writes `settings.txt` with that level; starting with it missing, and with a bad
      value, starts at off
- [x] The full level's figures agree with the Check title's `perf:` figures for the same run (within a period)
- [x] Each new check is built broken once and seen to fail on the console
- [x] By hand: the user cycles the overlay on R2D2 and the numbers read sensibly

Console runs: `docs/console-runs.md` (FTP to Aurora, the user launches the title).

## Comments

Resolved 2026-12-13 at 38b03d5 and its review fixes, e5b9a45, on the console from `$X360_SPLAT_DIR`:

| Run | Title | Result |
|-----|-------|--------|
| Screens run (`screens.txt`), at the review fixes | `splat_check.xex` | 180 passed, 0 failed, `exit: status 0` |
| `VIEWER_BREAK=cycle;unsaved;default` | `splat_check.xex` | starting off with no file and with an unknown one, the frame rate step, the step back to off and all three writes to `settings.txt` fail; B's same-flight check too, the overlay left on |
| `VIEWER_BREAK=off;forget;short` | `splat_check.xex` | starting off with no file and with an unknown one, the step to everything, the step back to off and starting at everything fail; B's same-flight check too |
| By hand | `default.xex` | the user cycled the overlay flying footwear_02 (998,880 Splats) and the numbers read sensibly; the level came back at the next launch; the log held nothing periodic |

- The overlay's text, logged at everything after six seconds, beside the `perf:` line for the same five seconds:
  60.0 fps against 298 frames in 5.02 s; frame 16 ms median, 18 ms p99 against 16.84 ms mean; GPU 0.41 ms median,
  0.51 ms p99 against 0.41 ms mean, 0.51 ms max; 0 vblanks missed in both. The console's clock reads whole
  milliseconds, so frame times show as 16 or 17 ms.
- The first good run failed the swaps' heap check by 176 bytes: a `perf:` line logged during the swaps, and newlib keeps
  heap that formatting floats takes. The screens run now logs `perf:` lines only while comparing the overlay.
- `settings.txt` is written on the drawing thread at each Back that changes the level; the write takes a frame or a
  few, once per press.
