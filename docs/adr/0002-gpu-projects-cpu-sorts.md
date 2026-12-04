# The GPU projects Splats; the CPU only sorts

Each frame every Splat's 3D shape has to become a 2D ellipse on screen. We do that in the vertex shader, repeated for
each of the quad's 6 vertices, rather than once per Splat on the CPU. The CPU is the expected bottleneck at 100k
Splats (culling, depth keys, radix sort, and copying draw records in sorted order) while Xenos has ALU to spare:
roughly 600k vertex invocations of about 60 instructions is 1–2 ms.

## Considered Options

- **CPU projects, GPU just rasterises screen-space quads.** The original plan in `AGENTS.md`. Rejected: about 100
  flops per Splat per frame on the threads that already sort.
- **Vertex shader fetches Splats by a sorted id from a texture.** Would avoid the CPU copy, but xsc can't fetch vertex
  data at a computed index and vertex textures carry unchecked caveats (xsdk `TODO.md`). Kept as a stage 6 option if
  the copy shows in the profile.
