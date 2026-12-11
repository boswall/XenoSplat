# 11: `.splat` Sources

**What to build:** `convert` also reads antimatter15 `.splat` files (32 bytes per Splat, little-endian, no SH) into the same Scene file, with the same options and report.

**Blocked by:** 10

**Status:** resolved

- [x] A `.splat` converted and read back matches its Source within the quantisation steps
- [x] A small `.splat` round trip keeps the PSNR floor

## Comments

- 2026-12-11, done. `splatconv/splat.py` reads a `.splat`: position and scale as little-endian float32 (scale already
  linear), R, G, B and opacity as bytes (`q / 255`), the rotation's w, x, y, z as bytes (`(q - 128) / 128`, then
  normalised). `convert` picks the reader by the Source's extension (`.splat`, any case; anything else is read as a
  `.ply`). It refuses a file whose length isn't a whole number of 32-byte Splats, an empty file, and a Splat whose
  rotation bytes are all 128.
- Checked against another tool: BMX Bicycle (CC BY 4.0, superspl.at) downloaded both as `.ply` and as `.splat` reads
  as the same 89,693 Splats, in another order. Matched up, positions and scales are equal, colours and opacities
  differ by under 1/255 and rotations by at most 1.7° (the `.splat`'s bytes). So the `.splat` keeps the `.ply`'s axes
  and the default `--up -y` holds for it.
- Tests: `tests/test_splat.py` (the reader: known records decode to known values; truncated, empty and zero-rotation
  files are refused); `test_a_splat_source_reads_back_within_the_scene_files_quantisation_steps` (a 40-Splat `.splat`
  through `convert` and back, each field within FORMAT.md's step; colour and opacity come back exactly, as they're
  bytes in both). Seen to fail: the colour channels read in reverse fails the round trip; rotation bytes decoded about
  127 fail the reader test (the round trip's 2.5° allows that one).
- PSNR floor: `assets/test/bmx_top.splat` is 6,000 Splats cut from BMX Bicycle's `.splat` as `unicorn_top.ply` was cut
  from the Unicorn (credited in `bmx_top.license.txt`). The floor test runs on both, each with its own floor, as PSNR
  depends on the Source. bmx_top keeps 67.1 dB at the Start camera, so its floor is 66.7. Broken on purpose: 12-bit
  positions give 60.2, 7-bit scales 62.6, 6-bit rotations 60.4. One field quantised at a time (start / half distance,
  dB): positions 80.6 / 73.5, scales 71.2 / 64.2, rotations 67.6 / 59.6, colours and opacities lossless. As with the
  Unicorn, the rotation costs most.
- The whole BMX Bicycle `.splat` converts with defaults to 89,693 Splats in 11 Chunks, 1,435,696 bytes, none dropped,
  68.4 dB at the Start camera. Not run on the console: this ticket has no console part, and the Scene file is the same
  format as from a `.ply`.
