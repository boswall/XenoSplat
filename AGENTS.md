# splat

A Gaussian splat viewer for the Xbox 360, built on xsdk. The workspace above this repo (`../AGENTS.md`) records how
xsdk and its toolchain are set up on this machine.

## Layout

- `viewer/`: the xsdk titles. The drawing core (`core.h`, the `splat_core` library) loads a Scene, culls chunks and
  depth-sorts splats on the CPU, has the GPU project each splat and draw instanced quads with a Gaussian pixel shader
  and alpha blending, and tears the Scene down. The screens (`screens.h`: the browser, loading on a worker thread
  (`load.h`), flying, the pause menu) take the pad and the time from their caller. Two titles are built from them: the
  Viewer, XenoSplat (`viewer/app/`, `default.xex`), which holds no checks; and the Check title (`viewer/check/`,
  `splat_check.xex`), which holds every check, the Benchmark, the scripted screens run and the `VIEWER_BREAK` breaks.
- `converter/`: runs on Fedora. Turns `.ply`/`.splat` into a console format: quantised, chunked, with LOD, **written
  big-endian**.
- `assets/`: small test scenes only (`assets/test/`). Keep large datasets out of git: the Sources in
  `assets/sources/`, each with its `license.txt`, are ignored.
- `tools/release.py`: builds the release archive, `dist/XenoSplat-<version>.7z` (both titles, the five bundled Scenes
  converted from `assets/sources/`, the Check title's files, the READMEs in `tools/release/`, `LICENSE`, and xsdk's
  licence and notices), and checks it; `--check ARCHIVE` checks one already written.
  The version is set once, in `viewer/CMakeLists.txt`'s `project()`.
- `.scratch/`: tickets for this repo.

## Rules

- The viewer runs on its own. Console runs use xsdk's tools and FTP, with the user launching the title:
  `docs/console-runs.md`. `../lab` isn't used.
- Expected scale: 10k splats at 60 fps is easy; 50k–100k at 30 fps needs optimisation; 250k+ needs LOD and streaming.
  The bottleneck to expect is CPU sorting and feeding the GPU, not rasterisation.

## Stages

1. Draw one triangle on the console (start from `../xsdk/samples/triangle`).
2. Textured, alpha-blended quads.
3. 10k instanced quads (`xsdk_gpu_draw_instanced`), with CPU and GPU time profiled.
4. CPU depth sort.
5. Load a converted scene and draw real Gaussians.
6. Optimise: AltiVec (`vec_*`), six hardware threads, command buffer reuse (recordings), streaming and LOD. GCC
   doesn't reach VMX128's own instructions or registers v64–v127; using them would need a toolchain change in xsdk.

## Using xsdk

xsdk (`../xsdk`) builds `.xex` titles for the retail dashboard. Its GPU layer drives Xenos directly.
- `../xsdk/docs/GUIDE.md`: the API, task by task.
- `../xsdk/docs/PITFALLS.md`: what breaks on the console.
- `../xsdk/xenos-toolchain/docs/xsc.md`: what the shader compiler accepts.
- `../xsdk/include/xsdk/*.h`: one line per call.

Ignore `../xsdk/CLAUDE.md`'s WSL/Windows paths: everything here runs natively on Fedora.

### Building a title

Start a new title by copying `../xsdk/samples/template` (or `triangle` for one that draws). Rename the CMake target;
the `.xex` and its log take its name. From the title's folder:

```sh
cmake -S . -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=$(realpath ../../xsdk)/cmake/xsdk.cmake \
  -DXSDK_TOOLCHAIN=$HOME/xsdk-gcc -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build
```

(The path to xsdk is relative to the title's folder; adjust it if the title isn't one level down.) Code builds with
`-Wall -Wextra -Werror`, so keep it free of warnings. Shaders join the build with
`xsdk_add_shaders(<target> a.vert a.frag b_vs.hlsl b_ps.hlsl)`, which writes `<target>_shaders.h`. CMake finds
glslang-xenon at `~/xsdk-gcc/bin/glslang`, which is installed. A build folder keeps its first compiler; use
`cmake --fresh` to change it. Ignore the `xenia_scan:` lines at link time: they only matter for Xenia.

### Running and checking

You can't see the screen. A title proves itself through its log, `<title>.log`, which xsdk writes beside the `.xex`:
- each check writes `PASS: <what>` or `FAIL: <what>`, then `checks: <n> passed, <m> failed`;
- every call that can fail logs its name and its NTSTATUS as `0x%08X` when it does;
- `exit: status <n>` is the last line. A log that stops before it means a hang or a crash at that point.

A change is done when the console's log shows its checks passing. Make each check able to fail: build it broken on
purpose once and see it fail. Check drawing by reading back pixels of a resolved frame, as the samples do. To deploy,
ask the user for a run, and read the log, follow `docs/console-runs.md`. Run from the console's hard disk: logging on
the USB stick costs about 230 times as much a line.

### Rules the console enforces without a word

Each of these works on a PC and breaks on the console. `../xsdk/docs/PITFALLS.md` has the symptoms and evidence.
- **Big-endian CPU.** Data made on a PC (`.ply`, tables) needs byte swapping (`__builtin_bswap32`). Better: have the
  converter write big-endian.
- **GPU memory takes `volatile uint32_t` stores** (or xsdk's `memcpy`). Memory from `xsdk_gpu_alloc` is
  write-combined, and a 64-bit store that isn't 8-byte aligned faults. VMX `vec_st` to a 16-byte aligned address is
  fine.
- **Call `xsdk_gpu_invalidate` after the CPU writes vertices, indices or texels**, or the GPU draws stale data. Don't
  rewrite memory a queued draw may still read: wait on its fence first. This matters for per-frame sorted instance
  buffers, so double-buffer them.
- **A resolve resets the render target, depth test, shaders and texture slot 0.** Set them again after it, each frame.
  Set a shader's literals again after each `xsdk_gpu_set_shaders`.
- **A vertex input's location fixes its usage:** 0 POSITION, 1 COLOR, 2 TEXCOORD, 3 and up TEXCOORD1 and up
  (`xsc.md`, "Interface conventions"). A layout element reaches the input whose location has its usage, so a
  TEXCOORD declared at location 1 silently reads the COLOR element instead.
- **Float constants go in whole groups of 4.** Use `xsdk_gpu_set_vertex_constants`/`_pixel_constants`. Pixel
  constants 252–255 belong to xsdk. Each stage has 256.
- **Each `xsdk_gpu_alloc` takes whole 64 KiB pages.** Allocate a few big blocks and sub-allocate: vertex streams and
  index lists on 4 bytes, textures on 4 KB, GPU-loaded constants on 64 bytes.
- **Indices are big-endian**, 16-bit unless `indices_32_bit`, up to 65535 per draw.
- **Shader subset (xost):** no bitwise ops, no `switch` fall-through, loops of at most 255 passes with constant
  counts, at most 64 registers. `sin`/`cos` are only accurate within -pi to pi and `atan` within -1 to 1, so reduce
  angles first. Use a polynomial or lookup table for `exp()` in the Gaussian if the compiler's is costly.
- **The GPU layer holds no locks.** Call it only from the drawing thread. Sorting and transforms can run on other
  hardware threads.
- **Sleeps run up to 1 ms long.** Pace frames with `xsdk_present_begin` and wait on fences, not sleeps.
- **Keep big arrays off the stack** (threads get 1 MB). Use `static` or the heap.
- **Use relative paths or `game:/...`.** A leading `/` goes to the kernel as a device path.
- **End the title on a button (Back)**, never on its own while the Guide may be open.
- **Don't destroy a mutex while another thread can still lock it.** Doing so corrupts the heap.

### Code

- C17 or C++23. Headers are in `../xsdk/include/xsdk/`. The title starts at `main`, after xsdk has opened the log.
- Check every call that can fail, and log it with its status as `0x%08X`.
- Facts about the kernel, the GPU or the `.xex` come from xsdk's docs, Xenia or libxenon. Never use Microsoft's SDK or
  leaked material.

## Agent skills

### Issue tracker

Local markdown tickets under `.scratch/<feature>/`; cross-repo work is ticketed in the other repo's `.scratch/`. See `docs/agents/issue-tracker.md`.

### Domain docs

Single-context: one `GLOSSARY.md` and `docs/adr/` at the repo root. See `docs/agents/domain.md`.
