# splat

A Gaussian splat viewer for the Xbox 360: scenes captured and trained on a PC are converted into a console format and
flown through on the console.

## Language

**Splat**:
One anisotropic 3D Gaussian of a **Scene**: a position, a shape (scale and rotation), an opacity and a single base
colour. It carries no view-dependent colour.
_Avoid_: point, Gaussian (alone), particle

**Scene**:
The set of **Splats** the viewer shows; one per launch, named beside the title.
_Avoid_: model, capture, cloud

**Source**:
A **Scene** as a PC tool wrote it, before conversion: a training `.ply` or an antimatter15 `.splat`.
_Avoid_: input file, raw scene

**Test scene**:
A small synthetic **Scene** the converter generates deterministically, so that the console's checks know exactly which
pixels to expect.
_Avoid_: fixture, sample scene

**Scene file**:
A **Scene** converted for the console: one `.xsplat` file, big-endian, made of **Chunks** and carrying a **Start
camera**.
_Avoid_: pack, bundle, asset, xsp

**Chunk**:
A spatially compact group of **Splats** within a **Scene file**, with its own bounding box; the unit the viewer culls,
and later the unit of LOD and streaming.
_Avoid_: block, cell, node, page

**Start camera**:
The viewpoint a **Scene file** opens at, chosen by the converter.
_Avoid_: default view, spawn

**Reference render**:
The PC's rendering of a **Scene file** (usually a **Test scene**) from a given camera, by the viewer's drawing rules,
giving the pixels the console's checks expect.
_Avoid_: golden image, expected frame

**Expected-pixels file**:
A **Reference render** cut down for the console: the camera, a tolerance, and the pixels to check with their expected
colours (`.pixels`).
_Avoid_: golden file, reference image

**Draw record**:
A **Splat** as the GPU reads it, expanded from the **Scene file** at load and copied each sort into draw order.
_Avoid_: vertex, instance data

**Benchmark**:
A run of the title that flies a fixed path from the **Start camera** and logs its timings, so runs can be compared.
_Avoid_: perf test, profile run
