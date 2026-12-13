# Running the Check title on the console

How to get a build of the Check title (`splat_check.xex`) onto the console, run it, and read what it logged. Use xsdk's
tools for this (`../xsdk/tools/net_log.py`, plus curl for FTP); nothing else is needed. The user launches each run from
Aurora, because the PC can't launch a title.

## Once: set up

1. **Aurora's FTP server.** Aurora, the dashboard the softmod loads, serves FTP while it's running. The user finds
   the console's address on Aurora's screen and the login in Aurora's settings. Keep all three in the environment
   (`X360_HOST`, `X360_USER`, `X360_PASS`), never in a repo.

2. **The drive's name on the FTP server.** The hard disk is `Hdd1` (listed 2026-12-05, beside `Usb0`, `System`,
   `HddX`, `SysExt` and `Game`). To see the drives again:

   ```sh
   curl ftp://$X360_HOST/ --user $X360_USER:$X360_PASS
   ```

3. **The install folder.** XenoSplat can be installed in any folder; each developer names theirs, as the FTP server
   sees it, in `X360_SPLAT_DIR` (kept with the login, e.g. in `~/.config/x360.env`), such as
   `export X360_SPLAT_DIR=Hdd1/Games/XenoSplat`. The Check title goes in its `tests` folder, `$X360_SPLAT_DIR/tests`,
   with the files its runs need beside it. Nothing here names a fixed folder.

4. **The log port.** Open UDP 7371 on this PC so the log can stream here:

   ```sh
   sudo firewall-cmd --add-port=7371/udp            # add --permanent to keep it after a reboot
   ```

### Run from the hard disk, not the USB stick

On the USB stick (FAT32), each log line cost 71 ms, against 0.31 ms on the hard disk (`xsdk_test`, 2026-12-04;
`../xsdk/docs/HARDWARE.md`, "What a line costs"). That's enough to wreck any timing the viewer logs. Three of xsdk's own
file checks also fail there, because they expect the hard disk's filesystem (FATX). Keep `X360_SPLAT_DIR` on the hard
disk (`Hdd1/...`).

## Each run

### 1. Build

```sh
cmake --build viewer/build          # makes viewer/build/splat_check.xex
```

### 2. Put the files beside the .xex

The Check title reads its inputs from beside the `.xex`: `scene.txt` naming the Scene file, the `.xsplat` itself, an
expected-pixels file for pixel checks, and `bench.txt` for a Benchmark. Add `net_log.txt` to stream the log, holding
this PC's address and the port:

```sh
PC=$(ip -4 route get 1.1.1.1 | grep -oP 'src \K[0-9.]+')
echo "$PC 7371" > /tmp/net_log.txt
```

Upload what changed. A Scene file can be tens of MB, so skip it when it hasn't changed since the last run:

```sh
for f in viewer/build/splat_check.xex /tmp/net_log.txt <scene.txt, .xsplat, ... as this run needs>; do
  curl -sS -T "$f" --ftp-create-dirs ftp://$X360_HOST/$X360_SPLAT_DIR/tests/ --user $X360_USER:$X360_PASS
done
```

A file the title doesn't need any more (an old `bench.txt`) stays on the console until it's deleted:
`curl ftp://$X360_HOST/ --user $X360_USER:$X360_PASS -Q "DELE $X360_SPLAT_DIR/tests/bench.txt"`.

### 3. Listen, then ask for the launch

Start the listener before the title starts, so no line is missed. Give it an upper bound: it runs until stopped
otherwise.

```sh
python3 ../xsdk/tools/net_log.py --out net_log --seconds 300 &
```

Then ask the user, saying exactly what to launch and what to do:

> Launch `<X360_SPLAT_DIR>/tests/splat_check.xex` from Aurora's file browser (with the folder spelled out). Wait for
> the frame, then press Back to end it.

The title shows its build in the bottom-left corner from its third frame (its fourth in a check run, whose first two are
checked), `splat check <commit>, built <time>`, and logs the same as its first `splat:` line, so both the screen and the
log say which build ran. A `+` after the commit means the viewer's files had changed since it.

Name the hard disk's folder each time: the USB stick may still hold an older copy of the title, and a launch of that
one leaves no new log in `$X360_SPLAT_DIR/tests` and nothing on the listener.

Say anything else the run needs as well, such as "fly around for 10 seconds" or "leave it for the Benchmark's 30
seconds, then press Back".

### 4. Read the result

Each run lands in its own file in `net_log/`, byte for byte the log the title writes beside its `.xex`:

```sh
LOG=$(ls -t net_log/*.log | head -1)
grep -E '^(FAIL:|checks:|bench:|exit:)' "$LOG"
```

- `checks: <n> passed, 0 failed` and `exit: status 0`: the run passed.
- `FAIL:` lines say what broke. A call that failed logs its name and its NTSTATUS as `0x%08X`.
- **No `exit:` line** means the title hung or crashed after the last line, or is still waiting for Back. Ask the
  user which. A GPU hang may need a power cycle.
- `net_log.py` reports lines lost on the way (`lines <n> to <m> never came`). When it does, read the whole log from
  the console instead:

  ```sh
  curl -sS ftp://$X360_HOST/$X360_SPLAT_DIR/tests/splat_check.log --user $X360_USER:$X360_PASS
  ```

  xsdk can read the log while the title runs, but whether Aurora's FTP server answers during a run hasn't been tried
  yet. Fetch it after the title ends until that's settled.

## Check runs

An expected-pixels file beside the Scene file (its name with `.pixels` for `.xsplat`) makes a check run: frame 1 is
drawn from that file's camera and its pixels checked. Before frame 2 the title tears the Scene down twice over, as
swapping Scenes will (waiting for the GPU, stopping the sort's workers, freeing), loads it again and checks the same
pixels, logged as `PASS: after loading again, <scene>: pixel ...`.

## Timing runs (free flight)

An expected-pixels file beside the Scene file makes a check run, which isn't timed. To time a Scene, upload it without
its `.pixels`, or delete that from the console, and leave the title running for at least 20 seconds before Back:
every 5 seconds it logs a line such as

```
perf: 256 of 512 Splats visible, 300 frames in 5.00 s, frame 16.67 ms mean 18.07 ms max, GPU 0.89 ms mean 0.89 ms max over 297 frames, 0 vblanks missed, 1 sorts, sort 0.09 ms mean 0.09 ms max, copy 0.01 ms mean 0.01 ms max
```

60 fps held means a mean frame of 16.7 ms and no vblanks missed. The GPU time is the frame's whole span on the GPU
(`viewer/perf.h`). The visible Splats are the mean over the period of those each frame drew: the Splats in the
Chunks the drawing thread culled down to (`viewer/cull.h`) when it asked for the sort it drew, which may be a frame or
two older than the frame while the camera moves. The sorts are those the drawing thread took in during
the period, with their times on the workers: none while the camera is still, as the order only changes once it turns
or sees other Chunks (`viewer/sort.h`).

The sort runs on four workers, on hardware threads 2 to 5. To time it against fewer, build with
`-DVIEWER_SORT_WORKERS=1` (1 to 4) in a folder of its own, as for a broken build below.

## Benchmarks

A `bench.txt` beside the title makes a run a Benchmark, unless an expected-pixels file makes it a check run. Its first
line gives the seconds the Benchmark runs, a whole number from 1 to 600; empty, it runs 30. The camera turns once round
the Start camera's target, starting and ending at the Start camera and always looking at the target; its distance eases
in to half the Start camera's at the middle of the orbit and back out, so the run passes close to the Scene. It doesn't
follow the pad. The title logs no `perf:` lines in a Benchmark, but every frame's times, and once the orbit ends, one
line:

```
bench: 89693 of 89693 Splats visible, 30.02 s, 1798 frames, 0 vblanks missed; min/median/p99: frame 16.00/16.00/18.00 ms, GPU 4.93/5.83/8.00 ms over 1799 frames, sort 36.99/37.23/37.48 ms, copy 6.03/6.17/7.87 ms over 600 sorts
```

- `<visible> of <total> Splats visible`: the mean over the orbit's frames of those in the Chunks each could see, and
  the Scene's.
- The seconds the orbit took, the frame times measured in it (one fewer than the frames drawn: each is the gap from
  one frame's start to the next), and the vblanks missed during it: none means 60 fps held throughout.
- Each measure's smallest, median and 99th percentile (nearest rank: the smallest sample at or above 99% of them), in
  ms: the frame time, from one `xsdk_present_begin` to the next; the GPU time, each frame's whole span on the GPU, with
  how many frames' clocks came back; and the sort and copy times on the worker of the sorts the drawing thread took in,
  with how many.

Frame times come in whole milliseconds, 16, 17 or 18 at 60 fps: `xsdk_present_begin` waits for the vblank in 1 ms
sleeps, so each frame starts on the kernel's 1 ms tick. The frames' count over the seconds gives the mean (1798 in
30.02 s is 16.7 ms); GPU, sort and copy times are exact to the microsecond.

The camera then stays at the Start camera until Back. The checks after Back are that the frames' cameras flew the whole
orbit back to the Start camera, and that the camera never rolled. Back before the orbit ends stops the run without a
`bench:` line, and the orbit's check fails. In a check run, `bench.txt` is ignored, and the log says so.

To compare two builds, or a build before and after a change, run each Benchmark on the same Scene with the same
`bench.txt` and compare the medians; the p99s show the worst frames, such as the close pass. Two Benchmarks of one
build agree within a few percent (ticket 13).

## Screens runs

`screens.txt` beside the Check title, whatever it holds, makes a screens run in place of the Scene: the title drives the
Viewer's screens with scripted presses and a clock it steps 1/60 s a frame (`viewer/check/screens_run.h` lists what it
needs beside it). It checks the browser on a missing folder (`screens_missing`, which must not exist) and an empty one
(`screens_empty`, which it makes), then on `scenes/`, holding `grid.xsplat`, `Many.xsplat`, `one_splat.xsplat`,
`Overlap.XSPLAT`, `truncated.xsplat` (a copy of `assets/test/broken_truncated.xsplat`), `one_splat.pixels`,
`Overlap.pixels`, a `notes.txt` and a folder `sub.xsplat`: the list's order, the highlighted Scene's title under it,
moving through it, A loading `one_splat` (the loading screen and its bar on A's frame, the Scene arriving on a later
one) and its pixels, its credit and the credit gone after five seconds, the Stats overlay (no `settings.txt` starting it
off, each Back stepping it and writing its level to `settings.txt`, its text logged beside a `perf:` line), the pause
menu (Resume, Start and B keeping the camera, Back to the Start camera, the dimmed backdrop, the info page and its
licence), Open another scene with B back and then A on `Overlap` and its info page's attribution, A on `truncated` (the
browser says why, and B returns to `Overlap`, its pixels checked), A on `Many` under a memory cap that can't hold it
(`Overlap` dropped, and the browser saying so), then under one that holds `Many` but not both (`Overlap` dropped, and
`Many` loaded, its info page saying "No licence given"), ten swaps between the two with the heap and GPU memory checked,
and Quit; then the screens opened twice more, with `settings.txt` holding an unknown level and then `overlay: all`, each
loading `one_splat` to check the overlay's level. Delete `screens.txt` after (`DELE $X360_SPLAT_DIR/tests/screens.txt`
from the server's root), or every later launch is a screens run.

## Viewer runs

The Viewer, `viewer/build/default.xex`, goes in `$X360_SPLAT_DIR` itself, with the Scene files in
`$X360_SPLAT_DIR/scenes/`. Its log, `default.log`, holds its start, each load with the time taken (from A to the first
frame flown), and failures; it writes no periodic lines. A `net_log.txt` beside it streams the log as for the Check
title. It keeps the Stats overlay's level in `settings.txt` beside it; delete the file to start with the overlay off.

## Broken builds

Each check is seen to fail once, from a build broken on purpose in its own folder. `VIEWER_BREAK` names the break
(`viewer/CMakeLists.txt` lists them and what each should fail: `focal`, `heading`, `quaternion`, `dilation`, `start`,
`pitch`, `roll`, `sort`, `follow`, `still`, `fence`, `bench`, `cull`, `reach`, `workers`, `reload`, `layout`,
`order`, `message`, `select`, `back`, `pause`, `resume`, `home`, `info`, `open`, `dim`, `quit`, `leak`, `loading`,
`blocking`, `keep`, `failure`, `dropped`, `retry`, `detail`, `licence`, `glyphs`, `credit`, `neighbour`, `cycle`,
`off`, `unsaved`, `default`, `forget`, `short`; a list such as `"start;pitch"` breaks several at once):

```sh
cmake -S viewer -B viewer/build-dilation -G Ninja -DCMAKE_TOOLCHAIN_FILE=$(realpath ../xsdk)/cmake/xsdk.cmake \
  -DXSDK_TOOLCHAIN=$HOME/xsdk-gcc -DCMAKE_BUILD_TYPE=RelWithDebInfo -DVIEWER_BREAK=dilation
cmake --build viewer/build-dilation
```

Upload its `.xex` in place of the good one for that run, and the good one again after it.

## Load failures (ticket 05)

`assets/test/` holds six broken Scene files beside `one_splat.xsplat`: `broken_magic`, `broken_version`,
`broken_truncated`, `broken_sizes`, `broken_layout` (the layout before Scene info) and `broken_info` (Scene info that
runs past the file's end) (`.xsplat`). Run each by uploading it with a `scene.txt` naming it. The title
logs one `FAIL:` with the reason and status, shows its error screen, checks that screen
(`PASS: the error screen was drawn`), and waits for Back; `exit: status 1` is what passes here.

With no `scene.txt` beside the title, the folder decides: no `.xsplat` at all is the missing-Scene case, more than one
the ambiguous one. Delete `scene.txt` and the `.xsplat` files that don't belong to the case before the launch.

## Without FTP: the USB stick

Until FTP is set up, the user copies the files to the stick's `apps/xsplat/<title>/`, moves the stick to the console,
and launches from there. `net_log.txt` still streams the log, so steps 3 and 4 work the same. Treat any timing from
these runs as invalid (see above).
