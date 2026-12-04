# 03: Reference render and expected-pixels file

**What to build:** The `render` command takes a Scene file and a camera and writes an expected-pixels file: the camera, frame size, tolerance (±4/255 per channel) and a list of pixel coordinates with expected 8-bit colours, big-endian. The Reference renderer matches the viewer's model exactly: base colour only, 3D covariance from scale and rotation projected to 2D, 0.3 px² added to the 2D diagonal, ±3σ cutoff, discard below alpha 1/255, back-to-front premultiplied blending in display space over the background colour. `testscenes` writes each Test scene's expected-pixels file beside it.

**Blocked by:** 02

**Status:** open

- [ ] The one-Splat Test scene's Reference render matches pixels worked out by hand in the test
- [ ] The expected-pixels file's layout is in the format spec and a test checks it
- [ ] The pixels chosen for each Test scene include the centre, an edge and the background
