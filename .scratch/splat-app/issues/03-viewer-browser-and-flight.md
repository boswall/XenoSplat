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

**Status:** resolved

**Label:** ready-for-agent

- [x] The Check title drives the screens with scripted presses: the browser lists its own Scenes folder in
      case-insensitive name order
- [x] A missing and an empty Scenes folder each show their message (pixels drawn), and Back from the browser ends
      the screens
- [x] A on a Test scene loads it, and after Start's camera its pixels match its expected-pixels file
- [x] Each new check is built broken once and seen to fail
- [x] `default.xex` runs on the console from `$X360_SPLAT_DIR` with a few Scene files in `scenes/`: the user browses,
      loads one, flies, quits; its log has the start, the load and `exit: status 0`, and the dashboard shows XenoSplat

Console runs: `docs/console-runs.md` (FTP to Aurora, the user launches the title).

## Comments

Resolved 2026-12-13 at e832465 and its review fixes, 0860be2, on the console from `$X360_SPLAT_DIR`:

| Run | Title | Result |
|-----|-------|--------|
| Screens run (`screens.txt`) | `splat_check.xex` | 26 passed, 0 failed, `exit: status 0` |
| `VIEWER_BREAK=order` | `splat_check.xex` | order FAILs, then the load and 3 pixels (A loads `grid`) |
| `VIEWER_BREAK=message` | `splat_check.xex` | both "shows its message" FAIL (0 text pixels on row 136) |
| `VIEWER_BREAK=select` | `splat_check.xex` | A loads `Overlap.XSPLAT`: the load and 3 pixels FAIL |
| `VIEWER_BREAK=back` | `splat_check.xex` | the 3 Back checks FAIL |
| Check run, `overlap` | `splat_check.xex` | 111 passed, 0 failed, as before |
| Viewer: browse, load `bmx` (89,693 Splats, 213 ms), fly, B, load `grid` (15 ms), Back | `default.xex` | start, both loads, `exit: status 0`; no periodic lines |

- The title made `screens_empty` with `FILE_OPEN_IF` on FATX.
- `ExLoadedImageName` gives the path in lower case, so the folder message reads `Hdd1:\games\xenosplat\...`.
- For later tickets:
  - A load tears the flown Scene down first (05 keeps it until the new one loads).
  - B from flight goes to the browser (until 04's pause menu).
  - The shoulder check can't tell a page from the list's end, as the test list is shorter than a page (12 rows).
