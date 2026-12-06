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
- 2026-12-06, real Sources: eight CC BY 4.0 `.ply` files from superspl.at are in `assets/sources/<name>/scene.ply`,
  each with its `license.txt` (the folder is gitignored). Splat counts: Unicorn Toy Figure 31,435; Suzanne 63,917;
  The Splat Lab 87,711; BMX Bicycle 89,693; R2D2 321,576; Footwear_02 1,000,000; Casual_03_Urban 3,932,654;
  Rat - vascular system 4,793,636. All are binary little-endian with 45 `f_rest_*` and no normals, and every one
  stores log scales. Findings:
  - Footwear_02, Casual_03_Urban and Rat store `opacity_linear` (already 0–1) instead of the logit `opacity`, so
    `read_ply` rejects them as missing `opacity`. Accept either, and skip the sigmoid for `opacity_linear`. A sample
    of Footwear's first 200k Splats reached 1.56, so clamp to 1.
  - Those three put `rot_*` before `scale_*`; `read_ply` looks properties up by name, so the order is harmless.
  - Smallest log scales in the first 200k Splats: R2D2 −41.1 (1.6e-18 m), Footwear −29.9, Rat −36.2. All are far
    below the half's smallest normal (about 6.1e-5 m, from 04's comment), so `to_half` will flush them to 0.
  - A cut-down Source committed to `assets/test/` for the PSNR floor needs its `license.txt` with it, crediting the
    author and saying it was changed (CC BY 4.0).
