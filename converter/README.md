# splatconv

Turns Gaussian splat **Sources** into **Scene files** (`.xsplat`) for the console viewer, and writes the **Test
scenes** the viewer's checks use, with their **Reference renders**. The formats, and the model the Reference renderer
shares with the viewer, are in `FORMAT.md`.

```sh
python3 -m venv --system-site-packages .venv   # Fedora's python3-numpy is enough; pytest comes from pip
.venv/bin/pip install pytest -e .              # -e: splatconv runs from any folder
.venv/bin/python -m pytest                      # the tests
.venv/bin/python -m splatconv convert scene.ply -o scene.xsplat [--up -y] [--rotate x,y,z] \
    [--background r,g,b] [--chunk-size 8192]   # or scene.splat
.venv/bin/python -m splatconv testscenes -o ../assets/test   # .ply, .xsplat and .pixels for each Test scene
.venv/bin/python -m splatconv render scene.xsplat -o scene.pixels [--eye x,y,z --target x,y,z] [--pixel x,y ...]
```

`convert` reads a trainer's `.ply` (logit `opacity`, or `opacity_linear` as some exporters write) or an antimatter15
`.splat` (by its extension: 32 bytes a Splat, little-endian, colours, opacities and rotations already bytes). It turns
the Source so that `--up` (its axis that points up, `-y` by default, as trainers and superspl.at write, and as `.splat`
files keep) lands on +Y, then turns it `--rotate` degrees about X, then Y, then Z. It drops Splats too faint to draw,
sorts the rest into Chunks, chooses a Start camera outside the bounds looking at their centre, and reports the Splat
count, Chunk count, file size and the PSNR quantisation cost at the Start camera. Measuring that PSNR renders the Scene
twice on the CPU: about 25 s for 300k Splats.
