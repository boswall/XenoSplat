# Scene file format (`.xsplat`), version 1

A Scene file holds one **Scene** for the console viewer, and its **Scene info**: where the Scene came from and the
licence it's under. Every multi-byte field is **big-endian**. Offsets are in bytes. With `info` the Scene info's
length padded up to a multiple of 16 (`ceil(info_bytes / 16) × 16`), the file is exactly
`80 + info + 48 × chunk_count + 16 × splat_count` bytes; a reader rejects any other length.

Version 1 is frozen, as written here (2026-12-13). It is the second layout to carry that number: the first had no Scene
info, and was dropped rather than kept as an older version (`docs/adr/0003-scene-info-in-scene-file.md`). A reader
rejects it: its `info_bytes` is 0. Any change to a field is version 2.

The bit widths and the 24-bit rotation were settled against real Sources in
`.scratch/splat-viewer/issues/10-real-ply-sources.md`: Reference renders before and after quantisation, at three camera
distances on five Sources, kept 56 dB or more with the whole format. In its place, a 32-bit rotation gained 0.4 to
3.9 dB for 4 more bytes a Splat, and 4 × s8 0.3 to 1.9 dB for 1 more byte (17, off the 16-byte grid); neither was
worth it.

## Layout

| Part       | Offset                        | Size                                    |
|------------|-------------------------------|-----------------------------------------|
| Header     | 0                             | 80                                      |
| Scene info | 80                            | `info_bytes`, then zeros to `info`      |
| Chunks     | 80 + info                     | 48 × chunk_count                        |
| Splats     | 80 + info + 48 × chunk_count  | 16 × splat_count                        |

The Chunks and the Splats start on 16-byte boundaries.

## Header (80 bytes)

| Offset | Type     | Field            | Meaning                                                         |
|--------|----------|------------------|-----------------------------------------------------------------|
| 0      | 4 bytes  | `magic`          | `XSPL`                                                          |
| 4      | u32      | `version`        | 1                                                               |
| 8      | u32      | `splat_count`    | Splats in the file, at least 1                                  |
| 12     | u32      | `chunk_count`    | Chunks in the file                                              |
| 16     | u32      | `chunk_size`     | the most Splats a Chunk holds; every Chunk but the last is full |
| 20     | u32      | `info_bytes`     | the Scene info's length, 1 to 4096                              |
| 24     | f32 × 3  | `start_position` | the Start camera's eye, metres                                  |
| 36     | f32 × 3  | `start_target`   | the point the Start camera looks at                             |
| 48     | u8 × 4   | `background`     | R, G, B in display space, then 0                                |
| 52     | f32 × 3  | `bounds_min`     | the smallest x, y, z of any Splat's position                    |
| 64     | f32 × 3  | `bounds_max`     | the largest                                                     |
| 76     | u32      | reserved         | 0                                                               |

Coordinates are right-handed, Y up, in metres as the Source gives them.

## Scene info (`info_bytes`, at most 4096)

UTF-8 text with no NUL, one `key: value` a line, each line ended by a newline (`\n`, no `\r`). A key is lower-case
letters and underscores; a colon and one space follow it. A value continues onto the next line when that line starts
with a space: the reader drops that one space and joins the lines with a newline. Zeros follow the text up to the next
16 bytes. A reader rejects Scene info of 0 bytes (the dropped layout) or over 4096, Scene info that runs past the
file's end, text that isn't UTF-8 or holds a NUL or a carriage return, a line that isn't `key: value` (or, after the
first, a continuation), a last line with no newline, and padding that isn't zeros.

| Key           | Value                                                                                       |
|---------------|---------------------------------------------------------------------------------------------|
| `title`       | the Scene's title                                                                           |
| `author`      | who made the Source                                                                         |
| `source`      | where it came from, such as its page                                                        |
| `licence`     | the licence the Scene is under, as the Source gives it; with no `licence` key, none is given |
| `attribution` | the credit the licence asks for, where it differs from the fields above; may run over lines |
| `changes`     | what the converter changed, as CC BY 4.0 asks to be said                                    |
| `converted`   | the date it was converted, `YYYY-MM-DD`                                                     |
| `converter`   | the converter and its version, `splatconv 1.0.0`                                            |
| `source_file` | the Source's file name                                                                      |

Every key is optional to a reader. Readers keep keys they don't know and ignore them. Characters the console's font
can't draw are kept as given; the viewer shows each as `?`.

## Chunk (48 bytes)

| Offset | Type    | Field           | Meaning                                                    |
|--------|---------|-----------------|------------------------------------------------------------|
| 0      | f32 × 3 | `box_min`       | the smallest x, y, z of the Chunk's Splats' positions      |
| 12     | f32 × 3 | `box_max`       | the largest                                                |
| 24     | u32     | `first_splat`   | index of the Chunk's first Splat                           |
| 28     | u32     | `splat_count`   | Splats in the Chunk                                        |
| 32     | f32     | `log_scale_min` | the smallest natural log of any scale in the Chunk         |
| 36     | f32     | `log_scale_max` | the largest                                                |
| 40     | u32 × 2 | reserved        | 0                                                          |

Chunks follow each other's Splats in order: Chunk *c* starts at `c × chunk_size`, so `chunk_count` is
`ceil(splat_count / chunk_size)`. A reader rejects a Chunk table that says otherwise.

## Splat (16 bytes)

| Offset | Type    | Field      | Decoding                                                                    |
|--------|---------|------------|-----------------------------------------------------------------------------|
| 0      | u16 × 3 | `position` | `box_min + q / 65535 × (box_max − box_min)`, per axis                        |
| 6      | u8 × 3  | `scale`    | `exp(log_scale_min + q / 255 × (log_scale_max − log_scale_min))`, per axis   |
| 9      | u8 × 3  | `rotation` | a 24-bit big-endian word, smallest-three (below)                            |
| 12     | u8 × 4  | `colour`   | R, G, B base colour in display space, then opacity; each `q / 255`          |

Scale is the standard deviation along the Splat's own axes, before rotation. A writer stores any scale under 0.1 mm
(`1e-4`) as 0.1 mm, so `log_scale_min` is at least `ln(1e-4)`: trained scales reach e^−41 m, which would spread the
Chunk's 256 levels over sizes no pixel shows (R2D2's round trip went from 48 to 61 dB with the floor), and the viewer's
half floats can't hold anything under 6.1e-5. Where a Chunk's range is empty
(`box_min == box_max` on an axis, or `log_scale_min == log_scale_max`), `q` is 0 and the value is the minimum.

### Rotation

A unit quaternion (w, x, y, z), components numbered 0 to 3, with the sign chosen so that its largest component is
positive. The 24-bit word holds:

| Bits  | Meaning                                                     |
|-------|-------------------------------------------------------------|
| 23    | 0                                                           |
| 22–21 | the number of the largest component                         |
| 20–14 | the first of the other three components, in number order   |
| 13–7  | the second                                                  |
| 6–0   | the third                                                   |

Each of the three is `(q − 64) / 63 × (1/√2)`. The largest is `sqrt(1 − a² − b² − c²)`. A decoded rotation lies
within about 2° of the original (2.5° is the tested bound).

# Expected-pixels file (`.pixels`), version 1

A **Reference render** of a Scene file from one camera, cut down to the pixels a check run reads back. `splatconv
render` writes one; `splatconv testscenes` writes `<name>.pixels` beside each Test scene, from its Start camera. Every
multi-byte field is **big-endian**. The file is exactly `64 + 8 × pixel_count` bytes; a reader rejects any other
length.

## Header (64 bytes)

| Offset | Type    | Field         | Meaning                                                              |
|--------|---------|---------------|----------------------------------------------------------------------|
| 0      | 4 bytes | `magic`       | `XPIX`                                                               |
| 4      | u32     | `version`     | 1                                                                    |
| 8      | u32     | `width`       | the frame's width in pixels, 1280                                    |
| 12     | u32     | `height`      | its height, 720                                                      |
| 16     | f32 × 3 | `eye`         | the camera's position                                                |
| 28     | f32 × 3 | `target`      | the point it looks at                                                |
| 40     | f32     | `fov_y`       | vertical field of view, degrees: 60                                  |
| 44     | f32     | `near`        | near plane, metres of view depth                                     |
| 48     | f32     | `far`         | far plane                                                            |
| 52     | u32     | `tolerance`   | how far each 8-bit channel may stray and still pass, 4               |
| 56     | u32     | `pixel_count` | pixels listed                                                        |
| 60     | u32     | reserved      | 0                                                                    |

## Pixel (8 bytes)

| Offset | Type  | Field | Meaning                                                    |
|--------|-------|-------|------------------------------------------------------------|
| 0      | u16   | `x`   | column, 0 at the left                                      |
| 2      | u16   | `y`   | row, 0 at the top                                          |
| 4      | u8 ×3 | `rgb` | the expected colour, R, G, B in display space              |
| 7      | u8    |       | 0                                                          |

`render` checks the pixels given with `--pixel`, or else chooses them: for up to 32 Splats spread through the Scene,
the centre and a pixel 2σ out along each of the ellipse's axes (an edge); then whichever of the frame's corners and
edge midpoints (8 px in) and its centre no Splat drew (the background).

## Drawing rules

The Reference renderer and the viewer draw by the same rules, so that a pixel outside the tolerance means a bug.

- **Camera.** Right-handed: forward is `normalize(target − eye)`, right is `normalize(forward × +Y)`, up is
  `right × forward`. No roll; a camera looking straight up or down is refused. A point's view coordinates are
  `(x, y, d)` along right, up and forward. The focal length is `f = height / 2 / tan(fov_y / 2)` pixels, the same
  across and down.
- **Pixel centres sit on whole coordinates**, as on the console (D3D9's convention). A point projects to
  `(width / 2 + f x / d, height / 2 − f y / d)`; row 0 is the top.
- **Clipping.** A Splat is drawn only if its centre's view depth lies strictly between `near` and `far`, and its
  centre lies inside the frustum widened 1.3 times: `|x/d| ≤ 1.3 × (width / 2) / f` and `|y/d| ≤ 1.3 × (height / 2) / f`.
  The margin lets a Splat just off the frame reach into it; without the cull, a Splat just past the near plane and far
  off to the side is blown up by the Jacobian into a quad many frames wide, which floods the frame. Its whole quad
  takes the centre's depth, so it is kept or dropped whole.
- **Shape.** The 3D covariance is `R S Sᵀ Rᵀ`, R from the rotation quaternion and S the diagonal of the scales. It goes
  to view space and is projected with the Jacobian at the centre,
  `J = [[f/d, 0, −f x/d²], [0, −f/d, f y/d²]]` (x/d and y/d aren't clamped; the cull above bounds them). Then 0.3 px²
  is added to both diagonal entries of the 2D covariance (the dilation; opacity isn't compensated for it).
- **Extent.** The quad lies along the 2D covariance's eigenvectors and reaches 3σ along each, σ the square root of
  that axis's eigenvalue: a pixel is covered when its offset is within ±3σ along **both** axes (a rectangle, not an
  ellipse). A renderer may draw a smaller quad, reaching `min(3, √(2 ln(255 × opacity)))` σ along each axis: beyond
  that, alpha is under 1/255 for every pixel, so the Alpha rule discards it anyway (the viewer does, to shade fewer
  pixels of faint Splats).
- **Alpha.** `alpha = opacity × exp(−(a² + b²) / 2)`, `a` and `b` the offset in σ along the two axes. A pixel with
  alpha below 1/255 is left alone.
- **Blending.** Splats are drawn in order of the centre's view depth, farthest first (equal depths keep the file's
  order), over a frame cleared to the background: `frame = colour × alpha + frame × (1 − alpha)`, in display space
  (no linearisation). The 8-bit result is `floor(255 × frame + 0.5)`; the renderer keeps full precision between Splats,
  where the console's 8-bit target rounds after each, which the tolerance covers.
- **Values** are the Scene file's, as decoded per the sections above, never the Source's.

Two of these rules can't fail a check at the ±4/255 tolerance in every Scene: alpha at 3σ is at most
255 × e^−4.5 ≈ 2.8/255, so the cutoff never shows, and the dilation shows only on Splats near a pixel across.
