# 08: The release zip

**What to build:** One script builds both titles, converts the five bundled Scenes (Unicorn Toy Figure, Suzanne, The
Splat Lab, BMX Bicycle, R2D2) from their Sources in `assets/sources/` with `--info` from each `license.txt`, and
writes `dist/XenoSplat-1.0.0.zip` in the installed layout: `default.xex`, `scenes/` (the five, and a `README.txt`
saying what goes there), `tests/` (the Check title and its files), and a top-level README covering installing anywhere
on the console, installing the converter (`pip install` from the repo), converting a Source, copying it into the
Scenes folder, the buttons, and each bundled Scene's credit. Before finishing, the script checks the zip: every
expected file present, every bundled Scene file read back by the converter's reader with a licence in its Scene info.
Publishing the zip is out of scope.

Spec: `.scratch/splat-app/spec.md` ("Release", "Done when", stories 52, 56–63).

**Blocked by:** 05, 06, 07

**Status:** resolved

**Label:** ready-for-agent

- [x] The script builds the zip from a clean checkout plus `assets/sources/`, and its check passes; removing a file
      or a licence makes the check fail
- [x] `pip install` of the converter into a fresh virtual environment gives a working `splatconv`
- [x] The Check title from the zip, run from `$X360_SPLAT_DIR/tests`, logs every check passing
- [x] The user installs the zip to `Hdd1/Games/XenoSplat` and uses the Viewer by hand: browses, loads each bundled
      Scene, cycles the overlay, reads a licence, quits
- [x] The Check title's Benchmark shows BMX Bicycle still holding 60 fps (0 vblanks missed)
- [x] The spec's status is set to resolved

Console runs: `docs/console-runs.md` (FTP to Aurora, the user launches the title).

## Comments

Resolved 2026-12-13 at c4c4a46 and its review fixes, 42112cc.

| Run | Result |
|-----|--------|
| `python3 tools/release.py` from a clean checkout plus `assets/sources/` | 27 s: both titles built, the five converted, `dist/XenoSplat-1.0.0.zip` (8.9 MB, 40 files) written, its check passed |
| `--check` on the zip with `tests/screens.txt` removed; with Suzanne converted `--no-licence`; with `default.xex` emptied | each fails with that one problem |
| `pip install ./converter` into a fresh venv | `splatconv` works, and converts Unicorn Toy Figure to the zip's bytes |
| The zip's XenoSplat folder copied over `Hdd1/Games/XenoSplat`, its Check title launched (screens run) | 180 passed, 0 failed, `exit: status 0` (titles of 28bdbf2: the review fixes change only the script and READMEs) |
| By hand, the zip's Viewer | the user browsed, loaded each of the five bundled Scenes (a launch each), cycled the overlay, read a licence and quit; only the bmx_bicycle launch reached the streamed log, loading in 266 ms |
| Benchmark, the zip's `bmx_bicycle.xsplat`, 30 s | 89,693 Splats, 1,801 frames in 30.02 s, 0 vblanks missed; frame 16/16/18 ms, GPU 4.08/5.19/7.78 ms, sort 6.62/6.74/7.16 ms min/median/p99 |

- The release README's `pip install "git+https://github.com/boswall/XenoSplat.git#subdirectory=converter"` needs the
  repo public, which it is (read without a login, 2026-12-13).
