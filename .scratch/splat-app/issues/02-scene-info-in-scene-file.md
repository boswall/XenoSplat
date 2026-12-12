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

**Status:** open

**Label:** ready-for-agent

- [ ] pytest: Scene info from `--info` and from each option reads back field for field; options override `--info`
- [ ] pytest: `changes`, `converted`, `converter` and `source_file` are always written; Test scenes are byte-identical
      across runs
- [ ] pytest: no licence fails unless `--no-licence`; more than 4 KB fails with a clear message; characters outside
      the font are kept as given
- [ ] pytest: the Scene info block and the Splats sit at the offsets `FORMAT.md` gives; the reader rejects the dropped
      layout, non-UTF-8 Scene info and Scene info that overruns
- [ ] Console: every Test scene's check run passes in the new layout; new broken Scene files (the dropped layout, a
      Scene info overrun) each log their `FAIL:` and show the error screen; one is seen to fail when the check is
      broken on purpose

Console runs: `docs/console-runs.md` (FTP to Aurora, the user launches the title).
