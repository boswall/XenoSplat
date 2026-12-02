# splat

A Gaussian splat viewer for the Xbox 360, built on xsdk.

## Layout

- `viewer/`: the xsdk title. The CPU transforms and depth-sorts splats; the GPU draws instanced quads with a Gaussian
  pixel shader and alpha blending.
- `converter/`: runs on Fedora. Turns `.ply`/`.splat` into a console format: quantised, chunked, with LOD.
- `assets/`: small test scenes only. Keep large datasets out of git.
- `.scratch/`: tickets for this repo.

## Rules

- The viewer must not depend on `../lab` at runtime. Use the lab only to deploy, capture and benchmark during
  development. Anything the viewer needs from the lab gets a ticket in `../lab/.scratch/`.
- Expected scale: 10k splats at 60 fps is easy; 50k–100k at 30 fps needs optimisation; 250k+ needs LOD and streaming.
  The bottleneck to expect is CPU sorting and feeding the GPU, not rasterisation.

## Stages

1. Draw one triangle on the console.
2. Textured, alpha-blended quads.
3. 10k instanced quads, with CPU and GPU time profiled.
4. CPU depth sort.
5. Load a converted scene and draw real Gaussians.
6. Optimise: VMX128, six hardware threads, command buffer reuse, streaming and LOD.
