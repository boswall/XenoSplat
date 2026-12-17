# XenoSplat

A Gaussian splat viewer for the Xbox 360. It runs as a homebrew title on a softmodded console, built with
[xsdk](https://github.com/xenosworks/xsdk), and draws with the console's Xenos GPU.

**Status: 1.0.1.** XenoSplat browses a Scenes folder beside it, loads a Scene on a worker thread, and flies through
it with the pad, sorting Splats on the CPU's spare hardware threads. A pause menu shows each Scene's credit and licence,
and a Stats overlay its timings. BMX Bicycle (about 90,000 Splats) holds 60 fps; Scenes of millions of Splats load, and
fly more slowly.

## Release

```sh
python3 tools/release.py        # writes and checks dist/XenoSplat-<version>.7z
```

It builds both titles, converts the five bundled Scenes from their Sources in `assets/sources/` (kept out of git, each
with superspl.at's `license.txt`), and writes the folder a console owner copies: `default.xex`, `scenes/`, `tests/`
(the Check title), a `README.txt` covering installing, converting with `splatconv`, the buttons and each bundled
Scene's credit, and the licences: `LICENSE.txt` and `THIRD_PARTY_NOTICES.txt`. It then checks the archive: every file
present, every bundled Scene readable with a licence, and the licence files holding the notices they must.

## How it works

- **`converter/`** (`splatconv`, Python) runs on a PC. It turns splat scenes into Scene files (`.xsplat`): quantised,
  chunked and written big-endian, so the console reads them without swapping bytes. It also writes the test scenes
  and their reference renders, which the viewer's checks compare against. The format is described in
  `converter/FORMAT.md`.
- **`viewer/`** (C17) is the console titles' drawing core and screens, and the two titles built from them: the Viewer,
  XenoSplat (`viewer/app/`, `default.xex`), which browses the Scenes folder beside it and flies the Scene chosen, and
  the Check title (`viewer/check/`), which holds the checks and the Benchmark. The vertex shader projects each splat to
  a screen-space ellipse, and the pixel shader draws it as an alpha-blended Gaussian. The CPU's job is to sort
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

Copy the release's XenoSplat folder anywhere on the console's hard disk and launch `default.xex` from the dashboard's
file browser; its `README.txt` has the buttons. The Check title, `tests/splat_check.xex`, writes its results to
`splat_check.log` beside it and can stream them to a PC over UDP. `docs/console-runs.md` covers the development loop:
uploading over FTP, streaming the log, and reading the results.

Run from the hard disk, not a USB stick. On FAT32, writing the log is slow enough to spoil any timing.

## Hardware

So far the viewer has been tested only on a real console: a Jasper running Aurora. It hasn't been tested in Xenia.

## Licence

XenoSplat's code (the viewer, the converter and the tools) is under the MIT licence: see `LICENSE`.

The licence doesn't cover the Scenes. Each splat capture belongs to its author and keeps its own licence, recorded
in the `license.txt` beside its Source and in the Scene info of each Scene file made from it. The release's bundled
Scenes and the crops in `assets/test/` are all under CC BY 4.0, and the release's `README.txt` credits each one. Don't
bundle a Source whose licence forbids what the release allows, such as a non-commercial (NC) one.

The titles link xsdk's `libxsdk.a`, which is MIT-licensed and carries some BSD-licensed code from libxenon and Xenia.
The release ships their notices in `THIRD_PARTY_NOTICES.txt`, as xsdk's `THIRD_PARTY_NOTICES.md` asks.
