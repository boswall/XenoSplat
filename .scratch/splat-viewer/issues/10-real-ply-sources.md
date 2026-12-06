# 10: Real `.ply` Sources

**What to build:** `convert` turns a trainer's `.ply` into a Scene file: undoes logit opacity, log scale and the SH base colour, drops higher SH bands (ADR 0001), converts to right-handed Y-up with `--rotate`/`--up` options, chooses a Start camera outside the bounds looking at their centre, takes a background colour (black by default), sorts Splats by Morton code and cuts Chunks of a configurable size (8,192 by default). The bit widths and the quaternion encoding (4 × s8 or 32-bit smallest-three) are settled here by measuring the PSNR of Reference renders before and after quantisation on a real Source; the floor becomes a test. It reports Splat count, Chunk count, file size and PSNR, and fails clearly on a `.ply` it can't read.

**Blocked by:** 03

**Status:** resolved

- [x] A real training `.ply` (kept out of git) converts, and its report is recorded in this ticket
- [x] The PSNR floor is a pytest on a small Source checked into `assets/test/`
- [x] The quaternion encoding and bit widths chosen are written into the format spec, with the measurements behind them in this ticket
- [x] A `.ply` missing required properties fails with a message naming them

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
- 2026-12-06, built: `splatconv convert` (`converter/splatconv/convert.py`). It reads `opacity` or `opacity_linear`
  (clamped to 1), turns `--up` onto +Y (default `-y`), then `--rotate x,y,z` degrees about X, Y, Z; drops Splats too
  faint to draw (opacity stored as 0, so no pixel could show them); chooses the Start camera; sorts by 63-bit Morton
  code; writes Chunks of `--chunk-size` (8,192); and reports counts, file size and PSNR at the Start camera.
  - **Up.** All eight real Sources are Y-down (each lies at y ≤ 0, and renders upside down as `+y`). The default turn
    is 180° about Z, not X: the two both put Y up but differ by 180° about Y. Turned about Z, The Splat Lab's text
    reads the right way from the Start camera and the Unicorn faces it; turned about X, both are seen from behind, the
    text mirrored. 180° about Z is the turn superspl.at's viewer applies to a `.ply`.
  - **Start camera.** It looks at the bounds' centre from in front and 19° above, from 2 × the bounds' half-diagonal
    away (the sphere around them just fills the 60° frame height). Full bounds, not percentiles: none of the eight
    Sources has floaters far enough out to matter.
- 2026-12-06, measurements. PSNR of Reference renders before and after quantising, one field at a time (others left
  float) and then the whole format, Chunks of 8,192 in Morton order. Cameras: Start, half its distance, and a side view
  at 0.6 of it. dB as start / half / side:

  | Variant                        | BMX Bicycle      | R2D2             | Suzanne          | The Splat Lab    | Unicorn          |
  |--------------------------------|------------------|------------------|------------------|------------------|------------------|
  | position u16                   | 74.9 / 69.5 / 73.0 | 81.0 / 75.1 / 77.4 | 85.8 / 77.9 / 81.1 | 73.5 / 66.8 / 78.5 | 80.3 / 73.6 / 74.6 |
  | position u12                   | 63.9 / 57.2 / 59.2 | 69.8 / 64.5 / 66.1 | 74.5 / 67.0 / 71.0 | 57.9 / 48.8 / 63.8 | 68.1 / 61.3 / 62.4 |
  | position u10                   | 56.1 / 48.6 / 51.1 | 64.0 / 58.4 / 60.2 | 68.3 / 60.4 / 65.5 | 46.2 / 37.0 / 52.9 | 60.5 / 52.7 / 54.5 |
  | scale u8 (log)                 | 72.8 / 65.9 / 67.6 | 55.4 / 48.6 / 50.8 | 74.9 / 67.1 / 70.9 | 67.3 / 62.0 / 67.3 | 67.3 / 60.6 / 61.2 |
  | scale u8, floor 0.1 mm         | 72.9 / 65.9 / 67.7 | 69.8 / 63.8 / 65.2 | 74.9 / 67.1 / 70.9 | 67.3 / 62.0 / 67.3 | 69.9 / 61.5 / 63.7 |
  | scale u6 (log)                 | 66.4 / 59.0 / 61.4 | 51.9 / 45.2 / 47.6 | 69.6 / 61.5 / 65.5 | 59.1 / 52.4 / 56.2 | 59.7 / 52.8 / 53.3 |
  | rotation smallest-three, 24 bit | 70.1 / 62.2 / 64.3 | 69.6 / 63.5 / 65.4 | 69.2 / 61.3 / 64.6 | 73.6 / 66.7 / 70.8 | 65.4 / 57.8 / 59.9 |
  | rotation smallest-three, 32 bit | 78.7 / 71.4 / 73.0 | 77.8 / 72.0 / 73.8 | 78.5 / 69.9 / 74.3 | 86.3 / 79.8 / 88.5 | 74.8 / 68.1 / 68.9 |
  | rotation 4 × s8                | 72.0 / 64.4 / 66.3 | 71.5 / 65.3 / 67.2 | 72.1 / 64.7 / 68.5 | 76.0 / 69.7 / 72.5 | 67.8 / 60.3 / 62.4 |
  | colour and opacity u8          | 72.1 / 66.2 / 66.9 | 69.7 / 64.2 / 64.0 | 71.2 / 63.6 / 67.3 | 70.7 / 66.2 / 71.7 | 71.2 / 64.9 / 64.4 |
  | whole format, no floor         | 67.8 / 60.7 / 62.8 | 55.2 / 48.4 / 50.6 | 67.5 / 59.8 / 63.1 | 65.3 / 60.0 / 65.2 | 64.0 / 56.7 / 58.3 |
  | **whole format (version 1)**   | 67.8 / 60.7 / 62.8 | 66.9 / 61.0 / 61.8 | 67.5 / 59.8 / 63.1 | 65.3 / 60.0 / 65.2 | 64.6 / 56.7 / 58.9 |
  | version 1, 32-bit rotation     | 69.4 / 63.3 / 65.0 | 67.8 / 62.0 / 62.5 | 70.4 / 62.6 / 66.3 | 65.7 / 60.6 / 66.4 | 68.6 / 60.6 / 62.0 |
  | version 1, rotation 4 × s8     | 68.6 / 61.9 / 63.8 | 67.3 / 61.4 / 62.2 | 69.2 / 61.7 / 65.2 | 65.6 / 60.4 / 65.6 | 66.3 / 58.2 / 60.4 |

- 2026-12-06, decided (in `converter/FORMAT.md`, now frozen): the 16-byte Splat stays as it was: position 3 × u16 in
  the Chunk's box, scale 3 × u8 log over the Chunk's range, rotation 24-bit smallest-three (7 bits a component),
  colour and opacity 4 × u8. In version 1's place, the 32-bit rotation gains 0.4–3.9 dB for 4 more bytes (20 a Splat);
  4 × s8 0.3–1.9 dB for one more (17, off the 16-byte grid). New: **scales under 0.1 mm are stored as 0.1 mm**. Trained scales reach e^−41 m
  (R2D2), which spread a Chunk's 256 log levels over sizes no pixel shows; the floor takes R2D2's whole format from
  48.4 to 61.0 dB at half distance and changes no other Source by more than 0.6 dB. It also settles 04's comment: no
  stored scale is under the half's smallest normal (6.1e-5), so `to_half` never flushes one. The Test scenes' bytes
  are unchanged (their smallest scale is 0.5 mm), so no viewer change or console run is needed.
- 2026-12-06, PSNR floor: `test_a_real_source_keeps_the_psnr_floor_through_quantisation` converts
  `assets/test/unicorn_top.ply` (6,000 Splats around the Unicorn's head, CC BY 4.0, credited in
  `unicorn_top.license.txt`) and needs 59.8 dB at the Start camera; it keeps 60.2. Broken on purpose: positions on 12
  bits 59.5, colours on 6 bits 55.1, rotations missing their last bits 49.3 (and the test was seen to fail with the
  last). Dropping the scale floor costs this Source only 0.1 dB (its smallest scale is e^−16), so
  `test_scales_under_a_tenth_of_a_millimetre_are_stored_as_a_tenth_of_a_millimetre` covers the floor instead.
- 2026-12-06, the eight real Sources converted with defaults (eight at once on 32 threads, so times are long):

  | Source                | Splats    | Chunks | Bytes      | Dropped | PSNR at Start | Time   |
  |-----------------------|-----------|--------|------------|---------|---------------|--------|
  | Unicorn Toy Figure    | 31,435    | 4      | 503,232    | 0       | 64.6 dB       | 4 s    |
  | Suzanne               | 63,917    | 8      | 1,023,136  | 0       | 67.5 dB       | 13 s   |
  | The Splat Lab         | 87,711    | 11     | 1,403,984  | 0       | 65.3 dB       | 6 s    |
  | BMX Bicycle           | 89,693    | 11     | 1,435,696  | 0       | 67.8 dB       | 7 s    |
  | R2D2                  | 321,576   | 40     | 5,147,216  | 0       | 66.9 dB       | 28 s   |
  | Footwear_02           | 998,880   | 122    | 15,988,016 | 1,120   | 66.2 dB       | 73 s   |
  | Casual_03_Urban       | 3,932,654 | 481    | 62,945,632 | 0       | 71.8 dB       | 257 s  |
  | Rat - vascular system | 4,793,636 | 586    | 76,726,384 | 0       | 65.9 dB       | 321 s  |

  Peak memory 3.3 GB (Rat). Footwear, Casual_03_Urban and Rat use `opacity_linear`; Footwear's Reference render from
  its Start camera was looked at and is upright, solid and coloured right. Nothing here has been on the console:
  ticket 14 loads a real 100k Scene there.
- 2026-12-06, review fixes: the last two rows of the measurements table were re-measured with the scale floor (the
  first 32-bit row had been measured without it, and 4 × s8 only alone), so both alternatives are compared like for
  like with version 1. The floor moved from 60.0 to 59.8 dB for margin; 12-bit positions (59.5) still fail it. A
  Source with neither opacity property is told it lacks "opacity (or opacity_linear)". Quaternion maths moved into
  `splatconv/quaternion.py` (shared by render, testscenes and convert), and `take`/`bounds` onto `Scene`; the Test
  scenes' bytes are unchanged. Not done: rejecting NaN or infinite values in a Source, which no real Source has shown.
  For the ticket's author: dropping Splats too faint to draw wasn't asked for. It is lossless (such a Splat's opacity is
  stored as 0, and no pixel can show it) and `convert` reports the count; Footwear_02 loses 1,120 of 1,000,000.
- 2026-12-06, decided by the ticket's author: keep dropping Splats too faint to draw.
