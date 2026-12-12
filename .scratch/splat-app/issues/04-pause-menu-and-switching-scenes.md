# 04: Pause menu and switching Scenes

**What to build:** Start while flying opens the pause menu over the last frame, frozen and dimmed, with the sort
workers idle. Its entries: Resume (also B or Start), Scene info (a placeholder until 06), Open another scene, Back to
the Start camera, Quit. Open another scene goes to the browser; B there returns to the same flight; A loads the new
Scene, tearing the old one down through the drawing core's teardown (fences waited on, workers stopped, nothing freed
while a worker can still reach it). Quit ends the title.

Spec: `.scratch/splat-app/spec.md` ("Viewer screens", stories 23–28).

**Blocked by:** 03

**Status:** open

**Label:** ready-for-agent

- [ ] Scripted: Start then Resume (and Start, and B) returns to flight with the same camera
- [ ] Scripted: fly away, then Back to the Start camera, and the Start camera's pixels match the expected-pixels file
- [ ] Scripted: Scene, menu, Open another scene, B returns to the first Scene's flight; then again with A, and the
      second Scene's pixels match its expected-pixels file
- [ ] Scripted: load-and-switch repeated many times leaves the heap and GPU memory where they started (no leak)
- [ ] Quit from the menu ends the title with `exit: status 0`
- [ ] Each new check is built broken once and seen to fail on the console

Console runs: `docs/console-runs.md` (FTP to Aurora, the user launches the title).
