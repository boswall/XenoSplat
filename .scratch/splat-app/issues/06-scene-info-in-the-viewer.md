# 06: Scene info in the Viewer

**What to build:** The Viewer shows each Scene's **Scene info**. Under the browser's list: the highlighted Scene's
title, Splat count and licence, read from that one file when it's highlighted. From the pause menu, the info page:
every Scene info field (title, author, source, licence, attribution, changes, converted, converter, source file), plus
the file's name, Splat count, Chunk count and size, wrapped to fit, characters the font lacks as `?`, "No licence
given" when there's none, closed with B back to the menu. After each load the credit "title · author · licence" (the
title alone with no licence) shows in a bottom corner for about five seconds, then fades.

Spec: `.scratch/splat-app/spec.md` ("Viewer screens", stories 7, 21–22, 29–34).

**Blocked by:** 02, 04

**Status:** open

**Label:** ready-for-agent

- [ ] Test scenes include one with a long attribution and characters outside the font, and one written with
      `--no-licence`
- [ ] Scripted: the browser's detail area draws text for the highlighted Scene and changes when the highlight moves
- [ ] Scripted: the info page draws the licence for a licensed Scene and "No licence given" for the other (checked
      against pixels of the expected text, as the error screen's check does)
- [ ] Scripted: the credit is drawn after a load and gone once the stepped clock passes five seconds
- [ ] Each new check is built broken once and seen to fail on the console

Console runs: `docs/console-runs.md` (FTP to Aurora, the user launches the title).
