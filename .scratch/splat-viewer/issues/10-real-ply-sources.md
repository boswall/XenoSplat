# 10: Real `.ply` Sources

**What to build:** `convert` turns a trainer's `.ply` into a Scene file: undoes logit opacity, log scale and the SH base colour, drops higher SH bands (ADR 0001), converts to right-handed Y-up with `--rotate`/`--up` options, chooses a Start camera outside the bounds looking at their centre, takes a background colour (black by default), sorts Splats by Morton code and cuts Chunks of a configurable size (8,192 by default). The bit widths and the quaternion encoding (4 × s8 or 32-bit smallest-three) are settled here by measuring the PSNR of Reference renders before and after quantisation on a real Source; the floor becomes a test. It reports Splat count, Chunk count, file size and PSNR, and fails clearly on a `.ply` it can't read.

**Blocked by:** 03

**Status:** open

- [ ] A real training `.ply` (kept out of git) converts, and its report is recorded in this ticket
- [ ] The PSNR floor is a pytest on a small Source checked into `assets/test/`
- [ ] The quaternion encoding and bit widths chosen are written into the format spec, with the measurements behind them in this ticket
- [ ] A `.ply` missing required properties fails with a message naming them

## Comments

- 2026-12-05, from ticket 04's review: the viewer stores scales as HALF4, and its `to_half` (`viewer/scene.c`) turns
  anything below a half's smallest normal, about 6.1e-5 m, into 0 (no denormals, and nothing saturates above 65504).
  Trained scales reach exp(-10) = 4.5e-5 m, so check a real Source's scale range against it; whether the GPU's half
  fetch takes denormals isn't known (xsdk docs/HARDWARE.md, "Vertex input, milestone 17", tested normal halves).
