# 02: Scene info inside the Scene file

**What to build:** The Scene file format starts again at version 1, now carrying **Scene info** (ADR 0003): its
length in the header, UTF-8 `key: value` lines (at most 4 KB) after the header and before the Chunk table, padded so
the Splats still start on 16 bytes. The earlier layout is dropped. `convert` takes `--info <license.txt>`
(superspl.at's `Title:`, `Author:`, `Source:`, `License:`, `License URL:`) and `--title`, `--author`, `--source`,
`--licence`, `--attribution`, each overriding `--info`; with no licence it fails unless given `--no-licence`. It always
writes `changes`, `converted`, `converter` and `source_file`, and its report lists the Scene info written.
`testscenes` writes CC0 Scene info with a fixed date, so Test scenes stay byte-identical. The console's reader takes
the new layout and rejects the dropped one and any Scene info block that isn't UTF-8 or overruns. Every Scene file in
`assets/test/` is written again; `FORMAT.md` is rewritten and frozen.

Spec: `.scratch/splat-app/spec.md` ("Scene file (`.xsplat`), version 1 again", "Converter").

**Blocked by:** None (can start immediately). Touches the reader and the broken Scene file checks that 01 moves: if
01 is in progress, merge after it.

**Status:** resolved

**Label:** ready-for-agent

- [x] pytest: Scene info from `--info` and from each option reads back field for field; options override `--info`
- [x] pytest: `changes`, `converted`, `converter` and `source_file` are always written; Test scenes are byte-identical
      across runs
- [x] pytest: no licence fails unless `--no-licence`; more than 4 KB fails with a clear message; characters outside
      the font are kept as given
- [x] pytest: the Scene info block and the Splats sit at the offsets `FORMAT.md` gives; the reader rejects the dropped
      layout, non-UTF-8 Scene info and Scene info that overruns
- [x] Console: every Test scene's check run passes in the new layout; new broken Scene files (the dropped layout, a
      Scene info overrun) each log their `FAIL:` and show the error screen; one is seen to fail when the check is
      broken on purpose

Console runs: `docs/console-runs.md` (FTP to Aurora, the user launches the title).

## Comments

### 2026-12-13: resolved

Scene info's length sits at header offset 20 (once reserved); the text follows the header, zeros pad it to 16 bytes,
and the Chunks and Splats follow (`converter/FORMAT.md`, frozen). The layout before it reads as Scene info of 0 bytes,
which both readers refuse. The console's reader (`viewer/scene.c`) and the converter's refuse the same Scene info: a
PC fuzz of 60,006 byte strings found no case where they disagree, and the C UTF-8 check matched Python's decoder on
50,000. pytest: 80 passed, Test scenes byte-identical across runs (their `.pixels` and `.ply` unchanged by the move).

`--info` joins `License:` and `License URL:` as the licence, `"<License>, <License URL>"`. Converting BMX Bicycle with
its `license.txt` gives 1,436,112 bytes (416 more than before), PSNR 68.4 dB as before.

Console, `splat_check` 249c869 from `Hdd1/Games/XenoSplat/tests`:

| Run              | checks              | exit | Notes                                                                 |
|------------------|---------------------|------|-----------------------------------------------------------------------|
| one_splat        | 31 passed, 0 failed | 0    |                                                                       |
| stretched        | 79 passed, 0 failed | 0    |                                                                       |
| overlap          | 111 passed, 0 failed| 0    |                                                                       |
| grid             | 195 passed, 0 failed| 0    |                                                                       |
| many             | 217 passed, 0 failed| 0    |                                                                       |
| surround         | 185 passed, 0 failed| 0    |                                                                       |
| faint            | 53 passed, 0 failed | 0    |                                                                       |
| broken_layout    | 2 passed, 1 failed  | 1    | no Scene info, as in the layout before it; error screen drawn          |
| broken_info      | 2 passed, 1 failed  | 1    | Scene info of 4000 bytes runs past the file's end; error screen drawn  |
| broken_magic     | 2 passed, 1 failed  | 1    | wrong magic; error screen drawn                                        |
| broken_version   | 2 passed, 1 failed  | 1    | version 2, expected 1; error screen drawn                              |
| broken_truncated | 2 passed, 1 failed  | 1    | 376 bytes, the header says 384; error screen drawn                     |
| broken_sizes     | 2 passed, 1 failed  | 1    | 384 bytes, the header says 400; error screen drawn                     |
| Benchmark, BMX   | 7 passed, 0 failed  | 0    | `bench:` below                                                         |
| break `layout`   | 7 passed, 0 failed  | 0    | broken_layout loads (`PASS: broken_layout.xsplat loaded`): no FAIL     |

```
bench: 89693 of 89693 Splats visible, 30.02 s, 1801 frames, 0 vblanks missed; min/median/p99: frame 16.00/16.00/18.00 ms, GPU 4.07/5.19/7.77 ms over 1802 frames, sort 6.63/6.73/7.14 ms, copy 1.61/1.80/2.52 ms over 1800 sorts
```

