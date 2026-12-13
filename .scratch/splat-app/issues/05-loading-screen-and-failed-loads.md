# 05: Loading screen, and a failed load keeps your Scene

**What to build:** Loading a Scene runs on a worker thread: it reads the file, checks it and expands its Draw
records, reporting bytes read and Splats expanded, while the drawing thread shows "Loading <title>" with a progress
bar and makes every GPU call itself. A Scene file that can't be opened (not a Scene file, the dropped layout, cut
short, too large for memory) shows why in the browser, and the Scene being flown stays loaded. If memory can't hold
both, the current Scene is dropped first and the message says so. There is no size limit beyond memory.

Spec: `.scratch/splat-app/spec.md` ("Viewer screens", stories 13–17).

**Blocked by:** 04

**Status:** resolved

**Label:** ready-for-agent

- [x] Scripted: while a Scene loads, the loading screen is drawn (text pixels present) and the title keeps
      presenting frames
- [x] Scripted: loading a broken Scene file from the Check title's Scenes folder shows its message in the browser, and
      B returns to the previous Scene, whose pixels match its expected-pixels file
- [x] A load that fails for memory after dropping the current Scene leaves the browser with the message saying so
      (forced in a check by a memory cap the Check title sets, `core_cap_memory`: a break makes a check fail, and this
      check has to pass)
- [x] Each new check is built broken once and seen to fail on the console
- [x] By hand: R2D2 loads from the hard disk with the loading screen shown

Console runs: `docs/console-runs.md` (FTP to Aurora, the user launches the title).

## Comments

Resolved 2026-12-13 at 74b6203 and its review fixes, f506eb1, on the console from `$X360_SPLAT_DIR`:

| Run | Title | Result |
|-----|-------|--------|
| Screens run (`screens.txt`), at f506eb1 | `splat_check.xex` | 160 passed, 0 failed, `exit: status 0`; 10 swaps: heap 11,512 bytes and physical pages 4,984 before and after |
| `VIEWER_BREAK=loading;failure;dropped;retry` | `splat_check.xex` | the loading screen's words and bar, both "shows why under the list", the memory message's words, and the drop that then loads fail; the script then derails |
| `VIEWER_BREAK=blocking`, at 74b6203 | `splat_check.xex` | the loading screen and "the load ends on a frame after A's" (0 frames) fail, nothing else |
| `VIEWER_BREAK=keep`, at 74b6203 | `splat_check.xex` | B after the broken file returns to no flight: Overlap's pixels fail |
| Viewer: load R2D2 (321,576 Splats, 5.1 MB) from the hard disk, then `bmx` from the pause menu, Quit | `default.xex` | loading screen with title and bar seen; R2D2 734 ms, `bmx` 234 ms; `exit: status 0` |

- The memory cap counts each Scene's file, Draw records and GPU memory; Overlap takes 134,088 bytes, Many 1,507,992.
- A drop for memory reads the file again from the start: a big Scene that runs out costs two reads.
- The tiny Test scenes load within a frame, so the bar is full on A's frame; R2D2 showed it filling by hand.
