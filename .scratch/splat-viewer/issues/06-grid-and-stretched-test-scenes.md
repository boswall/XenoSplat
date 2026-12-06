# 06: Grid and stretched Test scenes

**What to build:** Two more Test scenes prove projection and shape beyond one centred Splat: a grid of coloured round Splats across the screen, and stretched, rotated Splats at several orientations. Each comes with its Reference render, and both pass their check runs on the console.

**Blocked by:** 04

**Status:** resolved

- [x] Both Test scenes pass on the console
- [x] The stretched scene was seen to fail with the quaternion's components deliberately swapped
- [x] Both Test scenes are byte-identical across `testscenes` runs

Console runs: `docs/console-runs.md` (FTP to Aurora, the user launches the title).

## Comments

- 2026-12-05, from ticket 04: a build without the 0.3 px² dilation couldn't fail the one-Splat check run. Give the
  stretched scene a Splat thinner than a pixel across, so that removing the dilation fails a pixel, and build that
  broken once.
- 2026-12-06: built. `testscenes` writes `grid` (28 round Splats, 7 × 4, each its own colour) and `stretched` (five
  Splats flat on z = 0 at 0°, 30°, 60°, 90° and 135°; three tilted about Y, X and a slanted axis; and at the frame's
  centre a level Splat 0.16 px across). The tests check both against hand-worked projections and fail with the
  Reference renderer's dilation at 0. The viewer now takes the dilation as a camera constant, and `VIEWER_BREAK` names
  one break: `focal`, `heading`, `quaternion` (w and x swapped) or `dilation`.
- 2026-12-06, review: the thin Splat's first place put its checked pixel 0.88 px from its centre on a σ of 0.57 px,
  where 0.02 px of difference moved it 4/255. Moved to the frame's centre, level and dim, its pixel lies a whole pixel
  above it, and a 0.05 px shift moves it 3/255 at most; every other pixel moves 1/255 at most.
- 2026-12-06, console runs from `Hdd1/splat/`, build `2a7ea0c`, logs streamed with `net_log.py`:
  - `grid`: `checks: 96 passed, 0 failed`, `exit: status 0` (93 pixels).
  - `stretched`: `checks: 38 passed, 0 failed`, `exit: status 0` (35 pixels).
  - `VIEWER_BREAK=quaternion` on `stretched`: 9 edge pixels failed, black where the ellipses should reach
    (`pixel (326, 241) held 000000, expected 1C1301`); `checks: 29 passed, 9 failed`. The user saw the ellipses wrong.
  - `VIEWER_BREAK=dilation` on `stretched`: only the thin Splat's pixel failed, `pixel (640, 359) held 000000, expected
    110E0A`; `checks: 37 passed, 1 failed`. The dilation is now checked, as ticket 04 left for here.
  - `VIEWER_BREAK=focal` on `grid`: `checks: 9 passed, 87 failed`, so the grid's check fails too.
  - Byte-identical across runs: `test_test_scenes_are_the_same_bytes_every_run` covers all three Test scenes.
