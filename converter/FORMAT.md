# Scene file format (`.xsplat`), version 1

A Scene file holds one **Scene** for the console viewer. Every multi-byte field is **big-endian**. Offsets are in
bytes. The file is exactly `80 + 48 × chunk_count + 16 × splat_count` bytes; a reader rejects any other length.

Version 1 is not frozen yet: the Splat's bit widths and rotation encoding may change before
`.scratch/splat-viewer/issues/10-real-ply-sources.md` settles them against a PSNR floor. Freezing it is that ticket's
job; until then, the viewer and the converter change together.

## Layout

| Part   | Offset                        | Size                |
|--------|-------------------------------|---------------------|
| Header | 0                             | 80                  |
| Chunks | 80                            | 48 × chunk_count    |
| Splats | 80 + 48 × chunk_count         | 16 × splat_count    |

The Splats start on a 16-byte boundary.

## Header (80 bytes)

| Offset | Type     | Field            | Meaning                                                         |
|--------|----------|------------------|-----------------------------------------------------------------|
| 0      | 4 bytes  | `magic`          | `XSPL`                                                          |
| 4      | u32      | `version`        | 1                                                               |
| 8      | u32      | `splat_count`    | Splats in the file, at least 1                                  |
| 12     | u32      | `chunk_count`    | Chunks in the file                                              |
| 16     | u32      | `chunk_size`     | the most Splats a Chunk holds; every Chunk but the last is full |
| 20     | u32      | reserved         | 0                                                               |
| 24     | f32 × 3  | `start_position` | the Start camera's eye, metres                                  |
| 36     | f32 × 3  | `start_target`   | the point the Start camera looks at                             |
| 48     | u8 × 4   | `background`     | R, G, B in display space, then 0                                |
| 52     | f32 × 3  | `bounds_min`     | the smallest x, y, z of any Splat's position                    |
| 64     | f32 × 3  | `bounds_max`     | the largest                                                     |
| 76     | u32      | reserved         | 0                                                               |

Coordinates are right-handed, Y up, in metres as the Source gives them.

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

Scale is the standard deviation along the Splat's own axes, before rotation. Where a Chunk's range is empty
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
