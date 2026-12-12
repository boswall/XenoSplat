# 05: Loading screen, and a failed load keeps your Scene

**What to build:** Loading a Scene runs on a worker thread: it reads the file, checks it and expands its Draw
records, reporting bytes read and Splats expanded, while the drawing thread shows "Loading <title>" with a progress
bar and makes every GPU call itself. A Scene file that can't be opened (not a Scene file, the dropped layout, cut
short, too large for memory) shows why in the browser, and the Scene being flown stays loaded. If memory can't hold
both, the current Scene is dropped first and the message says so. There is no size limit beyond memory.

Spec: `.scratch/splat-app/spec.md` ("Viewer screens", stories 13–17).

**Blocked by:** 04

**Status:** open

**Label:** ready-for-agent

- [ ] Scripted: while a Scene loads, the loading screen is drawn (text pixels present) and the title keeps
      presenting frames
- [ ] Scripted: loading a broken Scene file from the Check title's Scenes folder shows its message in the browser, and
      B returns to the previous Scene, whose pixels match its expected-pixels file
- [ ] A load that fails for memory after dropping the current Scene leaves the browser with the message saying so
      (forced in a check by a break that caps memory)
- [ ] Each new check is built broken once and seen to fail on the console
- [ ] By hand: R2D2 loads from the hard disk with the loading screen shown

Console runs: `docs/console-runs.md` (FTP to Aurora, the user launches the title).
