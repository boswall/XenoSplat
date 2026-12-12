# 03: XenoSplat opens on the browser and flies a chosen Scene

**What to build:** The **Viewer**, `default.xex`: dashboard name XenoSplat, its own title ID, version 1.0.0 defined in
one place (the `.xex`'s version, the browser's heading, the log). It is built from 01's drawing core and holds no
checks. Its screens live in one module that each frame takes pad state (from any connected controller) and the time
from outside, never reading a controller or clock itself: the Viewer passes the real ones, the Check title a script
and a clock it steps. It opens on the browser: the `.xsplat` files directly inside the **Scenes folder** beside it, in
case-insensitive name order, first one highlighted; D-pad or left stick moves one entry, shoulders one page. A missing
or empty Scenes folder says where it looked. The folder listing clears its buffer before each kernel query (the FAT32
stick crash in xsdk `docs/HARDWARE.md`). A loads the highlighted Scene, for now on the drawing thread with no loading
screen, then flight works as today; Back in the browser quits. Text is xsdk's font at double size, inside the middle
90% of the frame. The Viewer's log: start (version, build), each load (name, Splat count, time taken), every failure
with its status; no periodic lines.

Spec: `.scratch/splat-app/spec.md` ("Viewer screens", stories 1–12, 18–20, 40, 42–44, 70–71).

**Blocked by:** 01

**Status:** open

**Label:** ready-for-agent

- [ ] The Check title drives the screens with scripted presses: the browser lists its own Scenes folder in
      case-insensitive name order
- [ ] A missing and an empty Scenes folder each show their message (pixels drawn), and Back from the browser ends
      the screens
- [ ] A on a Test scene loads it, and after Start's camera its pixels match its expected-pixels file
- [ ] Each new check is built broken once and seen to fail
- [ ] `default.xex` runs on the console from `$X360_SPLAT_DIR` with a few Scene files in `scenes/`: the user browses,
      loads one, flies, quits; its log has the start, the load and `exit: status 0`, and the dashboard shows XenoSplat

Console runs: `docs/console-runs.md` (FTP to Aurora, the user launches the title).
