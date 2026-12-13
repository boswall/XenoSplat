# splat

A Gaussian splat viewer for the Xbox 360: scenes captured and trained on a PC are converted into a console format and
flown through on the console.

## Language

**Splat**:
One anisotropic 3D Gaussian of a **Scene**: a position, a shape (scale and rotation), an opacity and a single base
colour. It carries no view-dependent colour.
_Avoid_: point, Gaussian (alone), particle

**Scene**:
The set of **Splats** the viewer shows at one time, from one **Scene file**.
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
camera** and its **Scene info**.
_Avoid_: pack, bundle, asset, xsp

**Chunk**:
A spatially compact group of **Splats** within a **Scene file**, with its own bounding box; the unit the viewer culls,
and later the unit of LOD and streaming.
_Avoid_: block, cell, node, page

**Scene info**:
What a **Scene file** says about where its **Scene** came from: its title, author, source, licence and attribution,
and how and when it was converted. It travels inside the **Scene file**, so the licence can't be separated from the
**Splats** it covers.
_Avoid_: metadata, credits, attribution (alone)

**Credit**:
The line the **Viewer** shows in a corner for five seconds after each load, from the **Scene info**: "title · author ·
licence", or the title alone when the **Scene info** gives no licence; the **Scene file**'s name stands in for a title
it doesn't give.
_Avoid_: attribution, caption, banner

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

**Viewer**:
The title a user runs to browse **Scene files** and fly through them, released as XenoSplat. It holds no checks.
_Avoid_: app, player, final build

**Scenes folder**:
The `scenes` folder beside the **Viewer**: the only place it lists **Scene files** from.
_Avoid_: library, scene directory

**Browser**:
The **Viewer**'s first screen: the **Scene files** in the **Scenes folder**, one highlighted, to choose one to fly.
_Avoid_: file picker, menu, library

**Screens**:
What the **Viewer** shows and how its buttons act, as one module taking the pad and the time from its caller:
the **Browser**, the loading screen, flying, the pause menu and info page. The **Check title** drives it with a
script.
_Avoid_: UI, states, scene manager

**Check title**:
The title that proves the **Viewer**'s drawing on the console: it runs the **Test scenes**' checks and the
**Benchmark**, and is built with the **Viewer**'s drawing code.
_Avoid_: test build, debug build

**Stats overlay**:
Timings and counts drawn over the **Scene** while flying, at one of three levels: off, frame rate only, or everything.
_Avoid_: HUD, debug text, stats for nerds

**Benchmark**:
A run of the title that flies a fixed path from the **Start camera** and logs its timings, so runs can be compared.
_Avoid_: perf test, profile run
