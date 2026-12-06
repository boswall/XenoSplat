# 05: Broken Scene files fail clearly

**What to build:** A missing or broken Scene file never crashes the title. `testscenes` also writes broken Scene files (wrong magic, wrong version, truncated, sizes that disagree with the file's length). For each, the title logs a `FAIL:` with the reason and status, shows a plain error screen, and waits for Back. With no Scene at all (no `scene.txt` and no `.xsplat`, or more than one `.xsplat` and no `scene.txt`) it does the same.

**Blocked by:** 04

**Status:** resolved

- [x] Each broken file logs its own reason on the console and the log reaches `exit:`
- [x] The missing-Scene and ambiguous-Scene cases are run on the console
- [x] A pytest checks that each broken file really is broken in the way it names

Console runs: `docs/console-runs.md` (FTP to Aurora, the user launches the title).

## Comments

- 2026-12-06: built. `testscenes` writes `broken_magic`, `broken_version`, `broken_truncated` (cut halfway through the
  last Splat) and `broken_sizes` (the header counts two Splats, the file holds one) beside the Test scenes, each tested
  broken as named against `read_scene_file`. The title logs every load failure as one
  `FAIL: <what>: <reason>: 0x<status>`, shows a plain error screen (heading, that line, "Press Back to quit") until Back,
  and checks the screen's pixels (`the error screen was drawn`). Where no call returned a status, the title names the
  failure with NT's: `0xC0000102` (STATUS_FILE_CORRUPT_ERROR) for a file that doesn't parse. Truncated and sizes reach
  the same length check, so their reasons differ in their numbers only.
- 2026-12-06, console runs from `Hdd1/splat/`, logs streamed with `net_log.py`; each reached `exit:`:
  - `broken_magic`: `FAIL: broken_magic.xsplat loaded: wrong magic 58 53 50 58: 0xC0000102`
  - `broken_version`: `FAIL: broken_version.xsplat loaded: version 2, expected 1: 0xC0000102`
  - `broken_truncated`: `FAIL: broken_truncated.xsplat loaded: 136 bytes, the header says 144: 0xC0000102`
  - `broken_sizes`: `FAIL: broken_sizes.xsplat loaded: 144 bytes, the header says 160: 0xC0000102`
  - no Scene: `FAIL: a Scene file was found: no scene.txt and no .xsplat beside the title: 0xC0000034`
  - two `.xsplat`, no `scene.txt`: `FAIL: ... more than one .xsplat beside the title: 0xC0000035`
  - each of those: `PASS: the error screen was drawn`, `checks: n passed, 1 failed`, `exit: status 1`; the user saw
    the error screen every time.
  - `-DVIEWER_BREAK=ON` (heading drawn in the background's colour) on `broken_magic`: the user saw no heading, and the
    log held `0 pixels of text` and `FAIL: the error screen was drawn`.
  - `one_splat` again: `checks: 14 passed, 0 failed`, `exit: status 0`.
