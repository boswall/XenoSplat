# 04: Pause menu and switching Scenes

**What to build:** Start while flying opens the pause menu over the last frame, frozen and dimmed, with the sort
workers idle. Its entries: Resume (also B or Start), Scene info (a placeholder until 06), Open another scene, Back to
the Start camera, Quit. Open another scene goes to the browser; B there returns to the same flight; A loads the new
Scene, tearing the old one down through the drawing core's teardown (fences waited on, workers stopped, nothing freed
while a worker can still reach it). Quit ends the title.

Spec: `.scratch/splat-app/spec.md` ("Viewer screens", stories 23–28).

**Blocked by:** 03

**Status:** resolved

**Label:** ready-for-agent

- [x] Scripted: Start then Resume (and Start, and B) returns to flight with the same camera
- [x] Scripted: fly away, then Back to the Start camera, and the Start camera's pixels match the expected-pixels file
- [x] Scripted: Scene, menu, Open another scene, B returns to the first Scene's flight; then again with A, and the
      second Scene's pixels match its expected-pixels file
- [x] Scripted: load-and-switch repeated many times leaves the heap and GPU memory where they started (no leak)
- [x] Quit from the menu ends the title with `exit: status 0`
- [x] Each new check is built broken once and seen to fail on the console

Console runs: `docs/console-runs.md` (FTP to Aurora, the user launches the title).

## Comments

Resolved 2026-12-13 at 4de183b and its review fixes, 990a99e, on the console from `$X360_SPLAT_DIR`:

| Run | Title | Result |
|-----|-------|--------|
| Screens run (`screens.txt`) | `splat_check.xex` | 100 passed, 0 failed, `exit: status 0`; 10 swaps: heap 11,512 bytes before and after, physical pages 4,984 before and after |
| `VIEWER_BREAK=pause` | `splat_check.xex` | the menu check and everything after it fail (55); the run stops at the swaps |
| `VIEWER_BREAK=resume;info` | `splat_check.xex` | the three "camera unchanged" and the two info page checks fail, nothing else |
| `VIEWER_BREAK=home` | `splat_check.xex` | Back to the Start camera's off-centre pixels fail |
| `VIEWER_BREAK=open` | `splat_check.xex` | "B in the browser goes back to the same flight" fails; the script then derails |
| `VIEWER_BREAK=dim;quit;leak` | `splat_check.xex` | the dimmed frame (000000, expected 522914), Quit, and both memory checks (heap 11,560 to 14,760 bytes, pages 5,032 to 5,512) fail |
| `VIEWER_BREAK=select` | `splat_check.xex` | the load and switch checks and their pixels fail; the swaps still balance |
| Viewer: load `bmx` (210 ms), menu, info page, Start camera, Open another scene, B, load `grid` (14 ms), Quit | `default.xex` | start, both loads, `exit: status 0` |

- `MmQueryStatistics`' `title.physical_pages` counts `xsdk_gpu_alloc`'s memory: the swaps' GPU check bites.
- Starting the sort workers again on each load leaves nothing on the heap.
- For later tickets:
  - A load still tears the flown Scene down first (05).
  - The info page is a placeholder naming the file (06).
  - Back while flying does nothing until the Stats overlay (07).
