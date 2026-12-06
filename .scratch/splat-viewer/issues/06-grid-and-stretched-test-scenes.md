# 06: Grid and stretched Test scenes

**What to build:** Two more Test scenes prove projection and shape beyond one centred Splat: a grid of coloured round Splats across the screen, and stretched, rotated Splats at several orientations. Each comes with its Reference render, and both pass their check runs on the console.

**Blocked by:** 04

**Status:** claimed

- [ ] Both Test scenes pass on the console
- [ ] The stretched scene was seen to fail with the quaternion's components deliberately swapped
- [ ] Both Test scenes are byte-identical across `testscenes` runs

Console runs: `docs/console-runs.md` (FTP to Aurora, the user launches the title).

## Comments

- 2026-12-05, from ticket 04: a build without the 0.3 px² dilation couldn't fail the one-Splat check run. Give the
  stretched scene a Splat thinner than a pixel across, so that removing the dilation fails a pixel, and build that
  broken once.
