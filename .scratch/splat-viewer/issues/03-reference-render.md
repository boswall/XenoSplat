# 03: Reference render and expected-pixels file

**What to build:** The `render` command takes a Scene file and a camera and writes an expected-pixels file: the camera, frame size, tolerance (±4/255 per channel) and a list of pixel coordinates with expected 8-bit colours, big-endian. The Reference renderer matches the viewer's model exactly: base colour only, 3D covariance from scale and rotation projected to 2D, 0.3 px² added to the 2D diagonal, ±3σ cutoff, discard below alpha 1/255, back-to-front premultiplied blending in display space over the background colour. `testscenes` writes each Test scene's expected-pixels file beside it.

**Blocked by:** 02

**Status:** resolved

- [x] The one-Splat Test scene's Reference render matches pixels worked out by hand in the test
- [x] The expected-pixels file's layout is in the format spec and a test checks it
- [x] The pixels chosen for each Test scene include the centre, an edge and the background

## Comments

- 2026-12-04: `splatconv render` and `splatconv/render.py`. `testscenes` now writes `<name>.pixels` beside each Test
  scene, rendered from the Scene file as stored. The expected-pixels layout and the full model (camera, pixel
  centres on whole coordinates, clipping on the centre's depth, Jacobian, rectangular ±3σ quad along the ellipse's
  axes, rounding) are in `converter/FORMAT.md`; ticket 04's vertex shader has to match that section.
- Hand-worked tests: the one-Splat scene (centre, 1σ, edge, diagonal, past the cutoff, corner), back-to-front order
  with the front Splat stored first, a Splat turned 90° about Z, and a camera other than the Start camera. Each was
  seen to fail with the model broken: no cutoff, reversed sort, no rotation, flipped screen y.
- The 0.3 px² dilation is below 8-bit resolution for the one-Splat scene, so no test catches its absence yet. The
  stretched Test scenes (ticket 06), with Splats thinner than a pixel, are where it shows.
- Review fixes: the file format moved to `splatconv/pixels_file.py` and the camera to `splatconv/camera.py`; each
  Test scene's file is tested for a background pixel; `--fov` dropped (the spec fixes 60°). The ±3σ cutoff can never
  fail a check at ±4/255 (alpha at 3σ is at most 2.8/255), as `FORMAT.md` now says; noted on ticket 04.
