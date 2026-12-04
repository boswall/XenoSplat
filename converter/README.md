# splatconv

Turns Gaussian splat **Sources** into **Scene files** (`.xsplat`) for the console viewer, and writes the **Test
scenes** the viewer's checks use, with their **Reference renders**. The formats, and the model the Reference renderer
shares with the viewer, are in `FORMAT.md`.

```sh
python3 -m venv --system-site-packages .venv   # Fedora's python3-numpy is enough; pytest comes from pip
.venv/bin/pip install pytest -e .              # -e: splatconv runs from any folder
.venv/bin/python -m pytest                      # the tests
.venv/bin/python -m splatconv testscenes -o ../assets/test   # .ply, .xsplat and .pixels for each Test scene
.venv/bin/python -m splatconv render scene.xsplat -o scene.pixels [--eye x,y,z --target x,y,z] [--pixel x,y ...]
```
