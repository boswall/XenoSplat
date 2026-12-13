# 06: Scene info in the Viewer

**What to build:** The Viewer shows each Scene's **Scene info**. Under the browser's list: the highlighted Scene's
title, Splat count and licence, read from that one file when it's highlighted. From the pause menu, the info page:
every Scene info field (title, author, source, licence, attribution, changes, converted, converter, source file), plus
the file's name, Splat count, Chunk count and size, wrapped to fit, characters the font lacks as `?`, "No licence
given" when there's none, closed with B back to the menu. After each load the credit "title · author · licence" (the
title alone with no licence) shows in a bottom corner for about five seconds, then fades.

Spec: `.scratch/splat-app/spec.md` ("Viewer screens", stories 7, 21–22, 29–34).

**Blocked by:** 02, 04

**Status:** resolved

**Label:** ready-for-agent

- [x] Test scenes include one with a long attribution and characters outside the font, and one written with
      `--no-licence`
- [x] Scripted: the browser's detail area draws text for the highlighted Scene and changes when the highlight moves
- [x] Scripted: the info page draws the licence for a licensed Scene and "No licence given" for the other (checked
      against pixels of the expected text, as the error screen's check does)
- [x] Scripted: the credit is drawn after a load and gone once the stepped clock passes five seconds
- [x] Each new check is built broken once and seen to fail on the console

Console runs: `docs/console-runs.md` (FTP to Aurora, the user launches the title).

## Comments

Resolved 2026-12-13 at 81d3b48 and its review fixes, ca888cb, on the console from `$X360_SPLAT_DIR`:

| Run | Title | Result |
|-----|-------|--------|
| Screens run (`screens.txt`), at the review fixes | `splat_check.xex` | 171 passed, 0 failed, `exit: status 0`; the credit's row 51,200 of 51,200 pixels background after five seconds |
| `VIEWER_BREAK=detail;licence;glyphs;credit` | `splat_check.xex` | the second entry's three rows under the list, both credit checks (48,016 of 51,200 background), Overlap's attribution row and Many's "No licence given" fail, nothing else |
| `VIEWER_BREAK=neighbour` | `splat_check.xex` | the six rows under the list fail, nothing else |

- Test scenes: `many` has no licence, and `overlap` a long attribution over two lines with a CJK character and an
  emoji; the converter's suite checks both (82 passed).
- Rows of text are checked against the same text drawn alone in a frame of its own, by where its colour's pixels lie.
- The info page scrolls (D-pad, left stick, shoulder buttons): 4 KB of Scene info doesn't fit its 12 rows at twice the
  font's size.
- The credit's five seconds run on while the pause menu is open.
