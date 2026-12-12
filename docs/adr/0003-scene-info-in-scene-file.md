# Scene info travels inside the Scene file

A Scene file carries its Scene info (title, author, source, licence, attribution) in the file itself, not in a file
beside it. Most Sources we use are CC BY 4.0, which needs credit wherever the Scene is shown; the Viewer shows that
credit on load and on its info page, so it has to have it. A Scene file gets copied by hand, over FTP and onto USB
sticks, and a separate info file is the one that gets left behind. The converter refuses to write a Scene file with no
licence unless told `--no-licence`.

The format had to change to hold it, and nothing had been released, so the layout with Scene info became version 1
and the earlier layout was dropped rather than kept as an older version: every Scene file made before was converted
again.

## Considered Options

- **A `<name>.info.txt` beside each Scene file.** No format change, and editable by hand. Rejected: the licence and
  the Splats it covers can part.
- **The new layout as version 2, still reading version 1.** Rejected: no Scene files had gone to anyone else, and a
  second layout in the Viewer would only have kept files with no licence loading.
