# 02: One-Splat Test scene as a Scene file

**What to build:** The converter exists, with the Scene file format written down and the first Test scene. `.xsplat` version 1 is specified in a format spec beside the converter: header (magic, version, Splat count, Chunk count, Chunk size, Start camera, background colour, bounds), Chunk table (bounding box, first Splat, count, scale range), and Splats of about 16 bytes (position 3 × u16 in the Chunk's box, scale 3 × u8 log-encoded, rotation quaternion 4 × s8, colour and opacity 4 × u8), all big-endian. The converter's CLI has a `testscenes` command that writes the one-Splat Test scene (one round Splat at a known place) as a training-layout `.ply` and as a Scene file; the `.ply` goes through the same reader `convert` will use.

**Blocked by:** None (can start immediately)

**Status:** resolved

- [x] Python 3 + numpy; pytest runs on Fedora
- [x] A Scene file read back matches the Test scene within each field's quantisation step
- [x] A test checks big-endian values at the offsets the format spec gives
- [x] `testscenes` writes byte-identical files on every run
- [x] The Test scene's `.ply` is read back through the `.ply` reader, not written straight to `.xsplat`

## Comments

- The format spec is `converter/FORMAT.md`. Version 1 isn't frozen: ticket 10 settles bit widths against the PSNR floor.
- To fit 16 bytes per Splat, rotation is a 24-bit smallest-three (2-bit index, three 7-bit components) for now, not
  4 × s8 (which would make 17 bytes). Ticket 10 measures whether that is good enough.
- Chunks are cut in the Scene's order for now; Morton ordering arrives with ticket 10.
- The Test scenes are generated into `assets/test/` (`one_splat.ply`, `one_splat.xsplat`).
