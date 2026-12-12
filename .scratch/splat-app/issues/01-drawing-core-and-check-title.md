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

**Status:** open

**Label:** ready-for-agent

- [ ] The drawing core builds as a part of its own; the Check title is built from it and holds every check, the
      Benchmark and the breaks
- [ ] Tearing a Scene down and loading it again within one run draws the same pixels (a check)
- [ ] Every Test scene's check run and every broken Scene file check passes on the console from
      `$X360_SPLAT_DIR/tests`, and a Benchmark logs one well-formed `bench:` line
- [ ] One break (e.g. `sort`) is built and seen to fail on the console after the move
- [ ] `docs/console-runs.md` uses `X360_SPLAT_DIR`; nothing names a fixed install folder

Console runs: `docs/console-runs.md` (FTP to Aurora, the user launches the title).
