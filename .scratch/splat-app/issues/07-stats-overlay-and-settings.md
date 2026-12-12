# 07: Stats overlay and settings.txt

**What to build:** Back while flying cycles the **Stats overlay**: off, frame rate (one line in a corner), everything
(frame, GPU, sort and copy times as median and 99th percentile over the last few seconds; vblanks missed; Splats
visible out of the total; Chunks drawn; sorts a second; the camera's position; memory in use; the build), drawn at
the font's own size inside the middle 90% of the frame. The level is written to `settings.txt` beside the Viewer
(`overlay: off|fps|all`) only when it changes, and read at start; a missing, unreadable or unknown value means off,
without an error. The Viewer's log has no periodic lines.

Spec: `.scratch/splat-app/spec.md` ("Viewer screens", stories 35–39).

**Blocked by:** 03

**Status:** open

**Label:** ready-for-agent

- [ ] Scripted: each Back steps the level; frame rate and everything draw text in their corner, and off draws none
      there
- [ ] Scripted: changing the level writes `settings.txt` with that level; starting with it missing, and with a bad
      value, starts at off
- [ ] The full level's figures agree with the Check title's `perf:` figures for the same run (within a period)
- [ ] Each new check is built broken once and seen to fail on the console
- [ ] By hand: the user cycles the overlay on R2D2 and the numbers read sensibly

Console runs: `docs/console-runs.md` (FTP to Aurora, the user launches the title).
