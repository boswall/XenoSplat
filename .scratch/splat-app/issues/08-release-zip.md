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

**Status:** open

**Label:** ready-for-agent

- [ ] The script builds the zip from a clean checkout plus `assets/sources/`, and its check passes; removing a file
      or a licence makes the check fail
- [ ] `pip install` of the converter into a fresh virtual environment gives a working `splatconv`
- [ ] The Check title from the zip, run from `$X360_SPLAT_DIR/tests`, logs every check passing
- [ ] The user installs the zip to `Hdd1/Games/XenoSplat` and uses the Viewer by hand: browses, loads each bundled
      Scene, cycles the overlay, reads a licence, quits
- [ ] The Check title's Benchmark shows BMX Bicycle still holding 60 fps (0 vblanks missed)
- [ ] The spec's status is set to resolved

Console runs: `docs/console-runs.md` (FTP to Aurora, the user launches the title).
