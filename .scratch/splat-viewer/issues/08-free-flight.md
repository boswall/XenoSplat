# 08: Free flight

**What to build:** The user can fly through a Scene. It opens at the Start camera; left stick moves, right stick looks (yaw and pitch, pitch clamped short of ±90°, no roll), triggers move down and up, clicking the left stick toggles fast movement, Start returns to the Start camera, Back quits. Field of view is 60° vertical; near and far planes and movement speed come from the Scene's bounds.

**Blocked by:** 04

**Status:** resolved

- [x] The user flies a Test scene on the console and each control does what it says
- [x] Start returns exactly to the Start camera: a check run's pixels match after flying away and pressing Start
- [x] Pitch can't pass the clamp; the camera never rolls

Console runs: `docs/console-runs.md` (FTP to Aurora, the user launches the title).

## Comments

- 2026-12-06: built. `viewer/flight.c` keeps eye, yaw and pitch; the left stick moves along forward and right, the
  right stick turns (yaw 2.0, pitch 1.5 rad/s, pitch clamped at ±89°), the triggers move along world Y, a left-stick
  click toggles 4× speed, Start puts back the Start camera exactly. Speed crosses the Scene's reach (bounds diagonal
  plus the Start camera's distance from their centre) in 8 s; near and far are 1/100 and 4× the reach in free flight,
  while a check run keeps the expected-pixels file's planes. In a check run, the frame after each Start is read back
  against the same expected pixels as frame 1; on Back, the pitch reached must not pass 89.001° and the camera's right
  axis must never lean out of the horizontal. Broken builds: `VIEWER_BREAK="start;pitch"` and `roll`.
- 2026-12-06: flying the grid to the pitch limits flashed the whole frame. A grid Splat just past the near plane and
  far off to the side (x/d ≈ 30) was blown up by the Jacobian into a quad about 100 frames wide, at 64.0-64.15° and
  79.7-79.75°; the Reference renderer flooded the frame at the same angles. The drawing rules now cull a Splat whose
  centre lies outside the frustum widened 1.3× (`cef986c`: `render.py`, `splat.vert`, `FORMAT.md`), with two converter
  tests. A sweep from -89° to 89° every 0.05° now lights no more than half the frame; on the console, no flash.
- 2026-12-06, console runs from `Hdd1/splat/`, grid check run, logs streamed with `net_log.py`:
  - `f4b5053`: the user tried every control, each did what it says. Two Starts (after 31.3 m and 448°, and 12.8 m):
    `checks: 284 passed, 0 failed`. Again, held to the clamp: pitch reached 89.000°, lean 0, 191 passed, 0 failed.
  - `cef986c` (the cull): no flash at either limit; Start after 627° of turning; pitch 89.000°, lean 0,
    `checks: 191 passed, 0 failed`, `exit: status 0`.
  - `cef986c` broken `start;pitch`: Start after 3.4 m and 421°, 80 after-Start pixels FAIL (frame 1's pass); pitch
    reached 120.000°, `FAIL: the flight's pitch never passed its clamp`; 110 passed, 81 failed, `exit: status 1`.
  - `cef986c` broken `roll`: the user saw the view tilted; lean 8.72e-02, `FAIL: the camera never rolled`, 82 of
    frame 1's pixels FAIL; 15 passed, 83 failed, `exit: status 1`.
