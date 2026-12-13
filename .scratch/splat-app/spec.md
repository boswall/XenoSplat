# Spec: XenoSplat 1.0.0, a Viewer for anyone's console

Status: resolved
Label: ready-for-agent

## Problem Statement

The title that draws Gaussian splats on the Xbox 360 is a proof of concept. It loads one Scene per launch, chosen by a
`scene.txt` or by being the only `.xsplat` beside it, and to see another the user has to copy files over FTP and
launch it again. Its checks, Test scenes, `bench.txt` and broken builds ship mixed in with it. Its timings only reach
the log, which nobody watching the TV can see. A Scene file says nothing about where its Splats came from, though most
Sources are CC BY 4.0 and need their author credited wherever they're shown. There is nothing to hand to someone else:
no package, no instructions, no Scenes to try.

## Solution

**XenoSplat**, the **Viewer**: a title (`default.xex`) that anyone can install in any folder on their console. It opens
on a browser of the **Scene files** in the **Scenes folder** beside it; the user picks one, flies through it, opens
another from a pause menu, and quits from the menu or the browser. A **Stats overlay** shows the frame rate, or every
timing and count, at the press of a button. Each Scene file now carries its **Scene info** (title, author, source,
licence, what was changed), which the Viewer shows as a credit after each load and in full on an info page.

The checks move to a separate **Check title** in a `tests` folder beside the Viewer. It is built from the Viewer's own
code, and as well as the drawing checks and the **Benchmark** it drives the Viewer's screens with scripted button
presses and checks what they draw.

The Scene file format starts again at version 1, now with Scene info, and the converter writes it from superspl.at's
`license.txt` or from options, refusing a Scene with no licence unless told otherwise. One script builds a release
zip: the Viewer, the Check title, five credited real Scenes and a README.

## User Stories

### Finding and opening a Scene

1. As a console owner, I want to install XenoSplat in whatever folder I like, so that it fits how I organise my hard
   disk.
2. As a console owner, I want XenoSplat to show its name on the dashboard, so that I can find it among my titles.
3. As a console owner, I want XenoSplat to open on a list of the Scene files in its Scenes folder, so that I can choose
   what to look at without editing any file.
4. As a console owner, I want the list sorted by name, ignoring case, so that I can find a Scene the way I'd expect.
5. As a console owner, I want the list to start at the top every time, so that the title always opens the same way.
6. As a console owner, I want only `.xsplat` files listed, not other files or folders, so that the list holds only what
   I can open.
7. As a console owner, I want the highlighted Scene's title, Splat count and licence shown under the list, so that I
   know what I'm about to open before I open it.
8. As a console owner, I want to move through the list with the D-pad or left stick, and a page at a time with the
   shoulder buttons, so that a long list is quick to get through.
9. As a console owner, I want A to open the highlighted Scene, so that opening one takes one press.
10. As a console owner with no Scenes folder or an empty one, I want to be told where XenoSplat looked and what to put
    there, so that I can fix it.
11. As a console owner, I want a long file name shown in full or clearly cut short, so that the list stays readable.
12. As a console owner, I want XenoSplat to read the highlighted Scene's details from that file alone, so that a USB
    stick full of Scenes doesn't make the list slow.

### Loading

13. As a console owner, I want a loading screen with the Scene's title and a progress bar, so that a big Scene from a
    slow drive doesn't look like a crash.
14. As a console owner, I want a Scene that can't be opened (not a Scene file, an older layout, cut short, too large for
    memory) to show me why in the browser, so that I know what's wrong with the file.
15. As a console owner, I want the Scene I was flying through kept when another fails to load, so that one bad file
    doesn't cost me my place.
16. As a console owner, I want to be told when the current Scene had to be dropped to make room for the new one, so
    that I'm not surprised when it's gone after a failure.
17. As a console owner, I want no fixed limit on a Scene's size, so that I can find out for myself how big a Scene my
    console can take.
18. As a console owner, I want each Scene to open at its Start camera, so that I start from a view that shows
    something.

### Flying

19. As a console owner, I want to fly with the controls I already know (left stick moves, right stick looks, triggers
    rise and fall, left stick click for fast flight), so that nothing I've learned changes.
20. As a console owner, I want any connected controller to work, so that I don't have to find controller 1.
21. As a console owner, I want the title, author and licence shown in a corner for about five seconds after a Scene
    loads and then fade, so that the author is credited without getting in the way.
22. As a console owner, I want only the title shown in that corner when a Scene has no licence, so that the credit
    never claims something the file doesn't say.

### Pause menu

23. As a console owner, I want Start to open a pause menu, so that everything else I can do is in one place.
24. As a console owner, I want the menu to offer Resume, Scene info, Open another scene, Back to the Start camera and
    Quit, so that I can do each without leaving the title.
25. As a console owner, I want the Scene frozen and dimmed behind the menu, so that the menu is readable and the
    console isn't drawing what I'm not watching.
26. As a console owner, I want Open another scene to take me to the browser, with B returning me to my flight, so that
    I can look without losing my place.
27. As a console owner, I want Back to the Start camera in the menu, so that I can get back to a known view when I'm
    lost.
28. As a console owner, I want Quit in the menu, so that I can leave XenoSplat from a flight.

### Scene info

29. As a console owner, I want an info page showing everything the Scene file says about its Scene (title, author,
    source, licence, attribution, what was changed, when and with what it was converted, the Source's file name), so
    that I know where it came from and how I may use it.
30. As a console owner, I want the info page to also show the file's name, its Splat count, its Chunk count and its
    size, so that I know what I'm looking at in numbers.
31. As a console owner, I want "No licence given" shown when a Scene has none, so that the absence is plain.
32. As a console owner, I want long attribution text wrapped, so that it fits on the screen.
33. As a console owner, I want any character the font can't draw shown as `?`, so that a name in another script never
    breaks the page.
34. As a console owner, I want B to close the info page, so that I'm back in the menu in one press.

### Stats overlay

35. As a console owner, I want Back, while flying, to cycle the Stats overlay through off, frame rate only and
    everything, so that I choose how much I see.
36. As a console owner, I want frame rate only to be one line in a corner, so that it costs nothing to leave on.
37. As a curious console owner, I want the full level to show frame, GPU, sort and copy times (median and 99th
    percentile over the last few seconds), vblanks missed, Splats visible out of the total, Chunks drawn, sorts a
    second, the camera's position, memory in use and the build, so that I can see why a Scene runs as it does.
38. As a console owner, I want the overlay's level remembered between runs, so that I set it once.
39. As a console owner, I want a missing or unreadable settings file to mean the overlay is off, without an error, so
    that deleting the file is always safe.

### Quitting

40. As a console owner, I want Back in the browser to quit, so that leaving takes one press from where XenoSplat
    starts.
41. As a console owner, I want Back while flying not to quit, so that one stray press doesn't end my flight.

### On the TV

42. As a console owner, I want every line of text inside the area TVs show, so that nothing is cut off at the edges.
43. As a console owner, I want menu, browser and info text large enough to read from a sofa, and the overlay small
    enough to fit in a corner, so that each does its job.
44. As a console owner with a 4:3 or interlaced TV, I want the picture scaled to it, so that XenoSplat works on the TV
    I have.

### Converting Scenes

45. As someone making Scenes, I want `convert` to read superspl.at's `license.txt` with `--info`, so that the credit
    comes straight from where I downloaded the Source.
46. As someone making Scenes, I want options to set or override the title, author, source, licence and attribution,
    so that I can credit a Source that came without a `license.txt`.
47. As someone making Scenes, I want `convert` to refuse a Scene with no licence unless I pass `--no-licence`, so that
    I can't forget a credit by accident.
48. As someone making Scenes, I want the converter to record what it changed (view-dependent colour removed, quantised
    to 16 bytes a Splat), with its own version and the date, so that the Scene file meets CC BY 4.0's duty to say what
    was changed.
49. As someone making Scenes, I want the converter to record the Source's file name, so that I can tell where a Scene
    file came from.
50. As someone making Scenes, I want Scene info over 4 KB refused with a clear message, so that I don't make a file
    the Viewer won't take.
51. As someone making Scenes, I want the converter's report to show the Scene info it wrote, so that I can check the
    credit before I copy the file.
52. As someone making Scenes, I want to install the converter with one `pip install`, so that I can use it without
    reading its code.

### The format

53. As a developer, I want the format with Scene info to be version 1, and the earlier layout dropped, so that there is
    one layout to read and nothing without a credit loads.
54. As a developer, I want the new version 1 frozen once written down, so that Scene files people make keep working.
55. As a developer, I want every Scene file made before, Test scenes included, converted again, so that nothing in the
    repo is in the dropped layout.

### Release

56. As a console owner, I want one zip holding XenoSplat, a Scenes folder with Scenes to try, the Check title and a
    README, so that I can install it by copying one folder.
57. As a console owner, I want five real Scenes in the zip (Unicorn Toy Figure, Suzanne, The Splat Lab, BMX Bicycle
    and R2D2), from easy to the console's limit, so that I can see what XenoSplat does before making my own.
58. As a console owner, I want the README to cover installing, converting a Source, copying it into the Scenes folder
    and the buttons, so that I can do all of it without help.
59. As an author of a bundled Scene, I want my credit in the README and in the Scene file, so that my licence is kept.
60. As the maintainer, I want one script to build both titles, convert the bundled Scenes and write the zip, so that a
    release is repeatable.
61. As the maintainer, I want the script to check the zip (every file present, every bundled Scene readable and
    licensed), so that a broken zip never leaves the PC.
62. As the maintainer, I want the version, 1.0.0, set in one place and shown in the `.xex`, the browser, the log and the
    zip's name, so that a report always says which release it came from.
63. As the maintainer, I want the bundled Scenes converted from Sources kept out of git, so that the repo stays small.

### The Check title

64. As a developer, I want the checks, Test scenes, expected-pixels files, broken Scene files, `bench.txt` and broken
    builds in a Check title separate from the Viewer, so that none of it ships in what users run.
65. As a developer, I want the Check title built from the Viewer's own drawing and screen code, so that what it proves
    is what users get.
66. As a developer, I want the Check title in the `tests` folder beside the Viewer, with its own Scenes folder, so that
    its files never appear in the Viewer's browser.
67. As a developer, I want the Check title to drive the browser, menu, info page, overlay and credit with scripted
    button presses and a clock it can step, so that screens I can't see are proven too.
68. As a developer, I want every existing drawing check, load-failure check and the Benchmark kept, so that the
    rework loses nothing that was proven.
69. As a developer, I want the install folder on my console taken from one variable in my environment, so that docs and
    scripts work wherever I put XenoSplat.

### Logging

70. As a developer, I want the Viewer to log its start, each load (name, Splat count, time taken) and every failure
    with its status, so that a user's log tells me what went wrong.
71. As a console owner running from a USB stick, I want the Viewer to log nothing periodic, so that logging doesn't
    cost frames on a slow drive.

## Implementation Decisions

### Shape

- Two titles from one codebase: the **Viewer** (XenoSplat, `default.xex`) and the **Check title**
  (`splat_check.xex`). Everything both need (Scene loading, culling, sorting, drawing, the screens and the overlay) is
  shared; the Viewer adds the real controllers and clock, the Check title its checks, Benchmark and scripted input.
- ADRs 0001 (base colour only) and 0002 (the GPU projects, the CPU sorts) stand. ADR 0003 records why Scene info is in
  the Scene file and why the format starts again at version 1.
- Installed layout, relative to wherever the user puts it:

  ```
  <install folder>/
    default.xex          XenoSplat
    settings.txt         written by the Viewer
    scenes/              the Scenes folder
    tests/
      splat_check.xex    the Check title
      scenes/            its Scenes folder for the browser checks
      ...                Test scenes, expected-pixels files, broken Scene files
  ```

- Both titles reach their files only through their own folder (`game:\`); neither knows where it's installed.
- The Viewer's dashboard name is XenoSplat, with its own title ID. The version, 1.0.0, is defined once and reaches the
  `.xex`'s version field, the browser's heading, the log and the release zip's name.

### Scene file (`.xsplat`), version 1 again

- The earlier layout is dropped, not kept as an older version (ADR 0003). The format spec beside the converter is
  rewritten to the new layout and frozen.
- The new layout is the earlier one with a Scene info block added: its length in the header, its bytes after the
  header and before the Chunk table, padded so that the Splats still start on a 16-byte boundary. The file's exact
  length still follows from the header, and a reader rejects any other length.
- Scene info is UTF-8 text, one `key: value` per line, at most 4 KB. Keys: `title`, `author`, `source`, `licence`,
  `attribution` (may continue over several lines), `changes`, `converted`, `converter`, `source_file`. Unknown keys are
  kept by readers and ignored. A Scene file with no `licence` key is valid; the Viewer shows "No licence given".
- A reader rejects a Scene info block that isn't valid UTF-8 or overruns its stated length.

### Converter

- `convert` gains `--info <license.txt>`, reading superspl.at's `Title:`, `Author:`, `Source:`, `License:` and
  `License URL:` lines, and options `--title`, `--author`, `--source`, `--licence` and `--attribution`, each
  overriding what `--info` gave. Without a licence from either, `convert` fails unless given `--no-licence`.
- The converter always writes `changes` ("Converted for the Xbox 360 by splatconv <version>: view-dependent colour
  removed, quantised to 16 bytes a Splat."), `converted` (the date), `converter` (its version) and `source_file`.
- The report lists the Scene info written. More than 4 KB of Scene info fails with a clear message.
- `testscenes` writes every Test scene with its own Scene info, licensed CC0, title naming the Test scene. Test scenes
  stay byte-identical across runs, so their `converted` field is fixed, not today's date.
- The converter installs with `pip install` from its folder in the repo.

### Viewer screens

- One module owns the Viewer's screens as states: browser, loading, flying, pause menu, info page. Each frame it takes
  the pad state (the buttons pressed, from any connected controller), the time, and what the load worker reports, and
  decides what to draw and what to start. It never reads a controller or a clock itself; the Viewer passes the real
  ones and the Check title a script. This is the seam the Check title tests through.
- Buttons:

  | State       | Button              | Does                                                                      |
  |-------------|---------------------|---------------------------------------------------------------------------|
  | Browser     | A                   | Load the highlighted Scene                                                |
  | Browser     | B                   | Back to the flight, if one is loaded                                      |
  | Browser     | Back                | Quit                                                                      |
  | Browser     | D-pad, left stick   | Move one entry                                                            |
  | Browser     | Shoulder buttons    | Move one page                                                             |
  | Flying      | Start               | Pause menu                                                                |
  | Flying      | Back                | Next Stats overlay level: off, frame rate, everything                     |
  | Flying      | Sticks, triggers, left stick click | Fly, as now                                                |
  | Pause menu  | A                   | Resume, Scene info, Open another scene, Back to the Start camera, Quit    |
  | Pause menu  | B, Start            | Resume                                                                    |
  | Info page   | B                   | Back to the pause menu                                                    |

- The browser lists the Scenes folder once on entry: `.xsplat` files directly inside it, case-insensitive name order,
  first entry highlighted. Folders and other files are skipped. The highlighted entry's header and Scene info are read
  from that one file when it's highlighted. A missing or empty Scenes folder shows where the Viewer looked.
- Listing a folder must clear the result buffer before each query to the kernel, as xsdk's own listing does: the FAT32
  stick driver leaves fields unwritten and the stale ones crash the title later (xsdk `docs/HARDWARE.md`). The current
  listing doesn't, and is fixed or replaced.
- Loading runs on a worker thread: it reads the file, checks it, and expands the Draw records, reporting progress in
  bytes read and Splats expanded. The drawing thread shows the loading screen meanwhile and makes every GPU call
  itself, since the GPU layer holds no locks. The current Scene stays loaded until the new one has loaded; if memory
  can't hold both, the current one is dropped first and the failure message says so. There is no size limit beyond
  memory.
- Swapping Scenes waits for the GPU to finish with the old Scene's buffers (its fences) and stops the sort workers
  before freeing anything. No mutex is destroyed while a worker can still lock it.
- The pause menu and info page draw over the last frame, kept as a dimmed texture, with the sort workers idle.
- The credit ("title · author · licence", or the title alone with no licence) shows in a bottom corner for about five
  seconds after each load, then fades.
- Text: xsdk's 10×20 font. The browser, menu, info page, loading screen and credit are drawn at twice its size; the
  overlay at its own size. Every line stays inside the middle 90% of the 1280×720 frame. Characters the font lacks
  show as `?`. The info page wraps long values.
- The Stats overlay's full level shows: frame, GPU, sort and copy times as median and 99th percentile over the last few
  seconds; vblanks missed; Splats visible out of the total; Chunks drawn; sorts a second; the camera's position; memory
  in use; the build. Its frame-rate level is one line.
- `settings.txt` beside the Viewer holds one line, `overlay: off|fps|all`, written only when the level changes. A
  missing, unreadable or unknown value means off, without an error.
- The Viewer's log: start (version and build), each load (name, Splat count, time taken), and every failure with its
  call and its status as `0x%08X`. No periodic `perf:` lines.

### Check title

- Takes over everything the current title does for testing: the check run against expected-pixels files, the broken
  Scene file checks, the Benchmark from `bench.txt`, and the build options that break a check on purpose.
- Adds checks of the Viewer's screens through scripted pad input and a stepped clock, read back as pixels of the
  resolved frame and as the screens' reported state, each logged `PASS:`/`FAIL:` (see Testing Decisions).
- Keeps `perf:` and `bench:` lines.

### Release

- A release script builds both titles, converts the five bundled Scenes from their Sources (kept out of git, each with
  its `license.txt`), and writes `XenoSplat-<version>.zip` holding the installed layout above, with a `README.txt` in
  the Scenes folder and a README at the top covering installing, converting with `splatconv`, the Scenes folder, the
  buttons and each bundled Scene's credit.
- The script checks the zip before finishing: every expected file present, and every bundled Scene file read back by
  the converter's reader with a licence in its Scene info.
- Publishing the zip is outside this spec.

### Docs and scripts

- Console-run docs and any deploy script take the install folder from `X360_SPLAT_DIR` (set by each developer,
  e.g. in `~/.config/x360.env`); the Check title goes to `$X360_SPLAT_DIR/tests`.

## Testing Decisions

- A good test checks only what a module shows the outside: the files the converter writes and reads, the lines a title
  logs, and the pixels it draws. No test reaches into the screens' internal state names, list scrolling arithmetic or
  sort internals.
- **Seam 1: the converter's commands, on the PC (pytest).** Existing tests (round trip, PSNR floor, offsets, Test scenes
  byte-identical, the one-Splat Reference render, bad Sources) carry over to the new layout. New:
  - Scene info from `--info` and from each option reads back field for field; options override `--info`;
  - the converter's own fields (`changes`, `converted`, `converter`, `source_file`) are always written;
  - no licence fails unless `--no-licence`; Scene info over 4 KB fails; text the font can't draw is kept as given;
  - the Scene info block sits at the offsets the format spec gives, and the Splats still start on 16 bytes;
  - a file in the dropped layout, and one whose Scene info overruns or isn't UTF-8, is rejected by the reader.
- **Seam 2: the Check title's log, on the console.** Existing checks carry over: each Test scene's pixels, each broken
  Scene file's `FAIL:` and error screen, one well-formed `bench:` line. New, through scripted pad input and a stepped
  clock into the Viewer's screens:
  - the browser lists the Check title's Scenes folder in case-insensitive name order, and its highlighted details match
    the file;
  - A loads the highlighted Scene and its pixels match its expected-pixels file;
  - a broken Scene file shows its message and leaves the current Scene drawn;
  - a missing and an empty Scenes folder each show their message;
  - each overlay level draws text in its corner, and off draws none there;
  - the info page shows the Scene's licence, and "No licence given" for a Scene without one;
  - the credit is drawn after a load and gone after the stepped clock passes five seconds;
  - the overlay level is written to `settings.txt` on change, and a missing or bad file starts at off;
  - Back to the Start camera restores the Start camera's pixels after flying away.
  Each new check is built broken once and seen to fail, as now.
- **The release** has no seam of its own: the script checks the zip, and the hand run below covers the rest.
- Prior art: the current title's check run, broken-file checks and Benchmark (`PASS:`/`FAIL:` from pixels of a
  resolved frame, after xsdk's samples and `xsdk_test`); the error screen's check that its text drew pixels; the
  converter's pytest suite.

### Done when

1. The release script builds the zip, and its own check passes.
2. The Check title, run from `$X360_SPLAT_DIR/tests` on the console, logs every check passing.
3. The maintainer has installed the zip to `Hdd1/Games/XenoSplat` and used the Viewer by hand: browsed, loaded each
   bundled Scene, cycled the overlay, read a licence, quit.
4. The Check title's Benchmark shows BMX Bicycle still holding 60 fps.

## Out of Scope

- Browsing anywhere but the Scenes folder: other folders, subfolders, the USB stick or other drives as such (the
  Viewer still runs from a stick, with its Scenes folder there).
- Remembering the last Scene, and any setting but the overlay's level (inverted look, flight speed and the like).
- A size limit on Scenes; LOD and streaming (still the way to make 250k+ Scenes smooth).
- Reading the dropped Scene file layout.
- Bundling Forest Path (CC BY-NC), Laundry Room (its Start camera sees nothing) or the 1M+ Scenes.
- Fixing Laundry Room's Start camera.
- Publishing the zip anywhere.
- Memory units and the disc drive.
- Everything already out of scope in the first spec: view-dependent colour, MSAA, fetching Splats from a vertex
  texture, `.spz`/`.ksplat` Sources, Xenia.

## Further Notes

- Follows `.scratch/splat-viewer/spec.md`, whose 14 tickets are resolved; that spec listed an in-title scene menu as
  out of scope, which this spec now covers.
- Every real Scene file made so far (on the console and in `assets/`) must be converted again after the format change.
- The Viewer can run from a USB stick, where a log line costs about 71 ms against the hard disk's 0.31 ms; hence no
  periodic logging in the Viewer.
- FATX names are at most 42 characters, so a Scene file name in the Scenes folder on the hard disk fits the browser at
  double size.
- Terms are in `GLOSSARY.md`: Viewer, Check title, Scene info, Scenes folder, Stats overlay.
