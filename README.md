# XenoSplat

A Gaussian splat viewer for the Xbox 360. It runs as a homebrew title on a softmodded console, built with
[xsdk](https://github.com/xenosworks/xsdk), and draws with the console's Xenos GPU.

**Status: early.** The viewer loads a Scene file and draws its splats correctly. The console's output matches a
reference render, checked pixel by pixel. So far it draws only small test scenes, and its camera is fixed. Next come
instanced drawing of many splats, a free-flying camera, CPU depth sorting, and conversion of real trained `.ply`
scenes (`.scratch/splat-viewer/issues/`).

## How it works

- **`converter/`** (`splatconv`, Python) runs on a PC. It turns splat scenes into Scene files (`.xsplat`): quantised,
  chunked and written big-endian, so the console reads them without swapping bytes. It also writes the test scenes
  and their reference renders, which the viewer's checks compare against. The format is described in
  `converter/FORMAT.md`.
- **`viewer/`** (C17) is the console titles' drawing core and screens, and the two titles built from them: the
  Viewer, XenoSplat (`viewer/app/`, `default.xex`), which browses the Scenes folder beside it and flies the Scene
  chosen, and the Check title (`viewer/check/`), which holds the checks and the Benchmark. The vertex shader projects each splat to a screen-space ellipse, and the
  pixel shader draws it as an alpha-blended Gaussian. The CPU's job is to sort
  (`docs/adr/0002-gpu-projects-cpu-sorts.md`). Splats carry a base colour only, with no spherical harmonics
  (`docs/adr/0001-base-colour-only.md`).
- **`assets/test/`** holds the small test scenes. Each comes as a `.ply` source, an `.xsplat` and the `.pixels` file
  the viewer expects to draw.

## Building

The viewer needs xsdk's toolchain and expects an xsdk checkout at `../xsdk`, next to this repo. Follow xsdk's
`docs/GETTING_STARTED.md` to build the toolchain, glslang-xenon and `libxsdk.a`. Then build the viewer:

```sh
cd viewer
cmake -S . -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=$(realpath ../../xsdk)/cmake/xsdk.cmake \
  -DXSDK_TOOLCHAIN=$HOME/xsdk-gcc -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build        # viewer/build/default.xex, the Viewer; viewer/build/splat_check.xex, the Check title
```

The converter needs Python 3.11 or newer and numpy:

```sh
cd converter
python3 -m venv .venv
.venv/bin/pip install pytest -e .
.venv/bin/python -m pytest
.venv/bin/python -m splatconv testscenes -o ../assets/test
```

## Running

Copy the `.xex` to the console's hard disk, with an `.xsplat` beside it (or a `scene.txt` that names one). Then
launch it from the dashboard's file browser and press Back to quit. If the Scene file has a `.pixels` file beside it,
the viewer draws from that file's camera and checks the frame against it.

The title writes its results to `splat_check.log` beside the `.xex`, and can also stream them to a PC over UDP.
`docs/console-runs.md` covers the full loop: uploading over FTP, streaming the log, and reading the results.

Run from the hard disk, not a USB stick. On FAT32, writing the log is slow enough to spoil any timing.

## Hardware

So far the viewer has been tested only on a real console: a Jasper running Aurora. It hasn't been tested in Xenia.
