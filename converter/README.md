# splatconv

Turns Gaussian splat **Sources** into **Scene files** (`.xsplat`) for the console viewer, and writes the **Test
scenes** the viewer's checks use. The format is in `FORMAT.md`.

```sh
python3 -m venv --system-site-packages .venv   # Fedora's python3-numpy is enough; pytest comes from pip
.venv/bin/pip install pytest -e .              # -e: splatconv runs from any folder
.venv/bin/python -m pytest                      # the tests
.venv/bin/python -m splatconv testscenes -o ../assets/test
```
