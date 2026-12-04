# 08: Free flight

**What to build:** The user can fly through a Scene. It opens at the Start camera; left stick moves, right stick looks (yaw and pitch, pitch clamped short of ±90°, no roll), triggers move down and up, clicking the left stick toggles fast movement, Start returns to the Start camera, Back quits. Field of view is 60° vertical; near and far planes and movement speed come from the Scene's bounds.

**Blocked by:** 04

**Status:** open

- [ ] The user flies a Test scene on the console and each control does what it says
- [ ] Start returns exactly to the Start camera: a check run's pixels match after flying away and pressing Start
- [ ] Pitch can't pass the clamp; the camera never rolls

Console runs go over FTP with the user launching the title until `../lab/.scratch/deploy-launch-log/issues/01-deploy-launch-collect-log.md` makes them hands-off; it is not a blocker.
