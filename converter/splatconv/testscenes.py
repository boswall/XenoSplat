"""Test scenes: small synthetic Scenes, the same bytes every run, so the console's checks know what to expect."""

from dataclasses import replace
from datetime import date
from itertools import permutations
from pathlib import Path

import numpy as np

from splatconv.ply import read_ply, write_ply
from splatconv.camera import Camera
from splatconv.pixels_file import write_expected_pixels
from splatconv.quaternion import about
from splatconv.render import reference_pixels
from splatconv.scene import Scene
from splatconv.scene_file import DEFAULT_CHUNK_SIZE, HEADER, chunks_offset, read_scene_file, write_scene_file
from splatconv.scene_info import for_scene


def _from_2m() -> dict:
    """The Start camera and background every Test scene so far shares: 2 m along +Z, looking at the origin, over
    black."""
    return {"start_position": np.array([0.0, 0.0, 2.0]), "start_target": np.array([0.0, 0.0, 0.0]),
            "background": np.array([0.0, 0.0, 0.0])}


def one_splat() -> Scene:
    """One round Splat at the origin, seen from 2 m along +Z."""
    return Scene(
        positions=np.array([[0.0, 0.0, 0.0]]),
        scales=np.array([[0.1, 0.1, 0.1]]),
        rotations=np.array([[1.0, 0.0, 0.0, 0.0]]),
        colours=np.array([[1.0, 0.5, 0.25]]),
        opacities=np.array([0.8]),
        **_from_2m(),
    )


def grid() -> Scene:
    """28 round Splats in 7 columns and 4 rows across the frame, each its own colour, seen from 2 m along +Z: checks
    that Splats project to the right places all over the screen."""
    columns, rows, step = 7, 4, 0.6
    column, row = np.meshgrid(np.arange(columns), np.arange(rows))
    column, row = column.ravel(), row.ravel()
    n = len(column)
    red, green = (column + 1) / columns, (row + 1) / rows
    return Scene(
        positions=np.stack([(column - (columns - 1) / 2) * step, (row - (rows - 1) / 2) * step, np.zeros(n)], axis=1),
        scales=np.full((n, 3), 0.05),
        rotations=np.tile([1.0, 0.0, 0.0, 0.0], (n, 1)),
        colours=np.stack([red, green, 1.0 - 0.5 * red], axis=1),
        opacities=np.full(n, 0.9),
        **_from_2m(),
    )


def stretched() -> Scene:
    """Stretched Splats at several orientations, seen from 2 m along +Z: checks covariance and rotation.

    The top row lies flat in the plane z = 0, each turned about Z by its own angle; the bottom row is tilted out of the
    plane about Y, X and a slanted axis. At the origin, which lands on the frame's centre pixel, lies a level Splat
    thinner than a pixel across (0.16 px): only the 0.3 px² dilation widens it enough to colour the pixels a whole
    pixel above and below its centre. It is dim, so that a sub-pixel difference between the console and the PC moves
    those steep pixels by less than the tolerance."""
    flat_angles = [0.0, 30.0, 60.0, 90.0, 135.0]
    tilted = [about([0, 1, 0], 60.0), about([1, 0, 0], 45.0), about([1, 1, 1], 50.0)]
    n_flat = len(flat_angles)
    positions = [[-1.6 + 0.8 * k, 0.5, 0.0] for k in range(n_flat)]
    positions += [[-0.8 + 0.8 * k, -0.5, 0.0] for k in range(len(tilted))] + [[0.0, 0.0, 0.0]]
    scales = [[0.12, 0.025, 0.0005]] * n_flat + [[0.12, 0.025, 0.025]] * len(tilted) + [[0.15, 0.0005, 0.0005]]
    rotations = [about([0, 0, 1], a) for a in flat_angles] + tilted + [about([0, 0, 1], 0.0)]
    n = len(positions)
    hue = np.arange(n) / n
    colours = np.stack([0.5 + 0.5 * np.cos(2 * np.pi * hue), 0.5 + 0.5 * np.cos(2 * np.pi * (hue - 1 / 3)),
                        0.5 + 0.5 * np.cos(2 * np.pi * (hue - 2 / 3))], axis=1)
    colours[-1] = [0.35, 0.28, 0.21]
    return Scene(
        positions=np.array(positions),
        scales=np.array(scales),
        rotations=np.array(rotations),
        colours=colours,
        opacities=np.full(n, 0.9),
        **_from_2m(),
    )


def many() -> Scene:
    """12,288 small round Splats in 128 columns and 96 rows filling the frame, seen from 2 m along +Z: more than one
    piece of an instanced draw (10,922 quads) and more than one Chunk, and the 10k Splats a frame is timed with. All lie
    on z = 0, so drawn in the file's order they are already back to front, as the Reference renderer keeps equal
    depths."""
    columns, rows = 128, 96
    column, row = np.meshgrid(np.arange(columns), np.arange(rows))
    column, row = column.ravel(), row.ravel()
    n = len(column)
    return Scene(
        positions=np.stack([(column - (columns - 1) / 2) * 0.03, (row - (rows - 1) / 2) * 0.022, np.zeros(n)], axis=1),
        scales=np.full((n, 3), 0.006),
        rotations=np.tile([1.0, 0.0, 0.0, 0.0], (n, 1)),
        # Blue never 0, so that no Splat is black on the black background, where its pixels couldn't fail.
        colours=np.stack([column / (columns - 1), row / (rows - 1), ((7 * column + 13 * row) % 16 + 1) / 16], axis=1),
        opacities=np.full(n, 0.9),
        **_from_2m(),
    )


def overlap() -> Scene:
    """Six stacks of three overlapping round Splats at different depths, seen from 2 m along +Z: checks the sort.

    Each stack lies on one line of sight from the Start camera, through a point on the plane z = 0: a red Splat in front
    (1.4 m deep), a green one in the middle (2.0 m) and a blue one behind (2.6 m), so that all three centres land on
    one pixel. The stacks hold their Splats in the file in each of the six orders of three, so that a draw in any order
    but back to front gets some stack's centre wrong, and the reverse gets every one wrong."""
    eye = np.array([0.0, 0.0, 2.0])
    reach = {0: 0.7, 1: 1.0, 2: 1.3}  # front, middle, back: the share of the way from the eye to the plane, and past it
    colour = {0: [1.0, 0.0, 0.0], 1: [0.0, 1.0, 0.0], 2: [0.0, 0.0, 1.0]}
    stacks = [(x, y) for y in (0.45, -0.45) for x in (-1.2, 0.0, 1.2)]
    positions, colours = [], []
    for (x, y), order in zip(stacks, permutations(range(3))):
        for rank in order:
            positions.append(eye + reach[rank] * (np.array([x, y, 0.0]) - eye))
            colours.append(colour[rank])
    n = len(positions)
    return Scene(
        positions=np.array(positions),
        scales=np.full((n, 3), 0.1),
        rotations=np.tile([1.0, 0.0, 0.0, 0.0], (n, 1)),
        colours=np.array(colours),
        opacities=np.full(n, 0.6),
        **_from_2m(),
    )


def surround() -> Scene:
    """512 round Splats on a ring 2 m round the Start camera at the origin, which looks along -Z: 64 columns, one each
    5.625 degrees, of 8 rows. The Splats go a column at a time from straight ahead round to the right, so that
    its Chunks of 64 Splats are 45-degree sectors of the ring: those ahead are drawn, those behind lie wholly behind the
    camera, which checks that culling them changes no pixel."""
    columns, rows, radius = 64, 8, 2.0
    column, row = np.meshgrid(np.arange(columns), np.arange(rows), indexing="ij")
    column, row = column.ravel(), row.ravel()
    n = len(column)
    angle = 2 * np.pi * (column + 0.5) / columns
    hue = column / columns
    brightness = 0.4 + 0.6 * (row + 1) / rows
    return Scene(
        positions=np.stack([radius * np.sin(angle), (row - (rows - 1) / 2) * 0.2, -radius * np.cos(angle)], axis=1),
        scales=np.full((n, 3), 0.05),
        rotations=np.tile([1.0, 0.0, 0.0, 0.0], (n, 1)),
        colours=brightness[:, None] * np.stack([0.5 + 0.5 * np.cos(2 * np.pi * hue),
                                                0.5 + 0.5 * np.cos(2 * np.pi * (hue - 1 / 3)),
                                                0.5 + 0.5 * np.cos(2 * np.pi * (hue - 2 / 3))], axis=1),
        opacities=np.full(n, 0.9),
        start_position=np.array([0.0, 0.0, 0.0]),
        start_target=np.array([0.0, 0.0, -1.0]),
        background=np.array([0.0, 0.0, 0.0]),
    )


FAINT_OPACITIES = [0.02, 0.05, 0.1, 0.15, 0.2, 0.3, 0.9]


def faint() -> Scene:
    """Seven round white Splats in a row, from nearly invisible to nearly opaque, seen from 2 m along +Z: checks that a
    faint Splat's quad reaches as far as its alpha stays at 1/255 or more, which is short of 3 standard deviations for
    any opacity under about 0.35 (FORMAT.md, "Extent"). Its pixels are chosen to show it (faint_pixels)."""
    n = len(FAINT_OPACITIES)
    return Scene(
        positions=np.stack([(np.arange(n) - (n - 1) / 2) * 0.5, np.zeros(n), np.zeros(n)], axis=1),
        scales=np.full((n, 3), 0.06),
        rotations=np.tile([1.0, 0.0, 0.0, 0.0], (n, 1)),
        colours=np.ones((n, 3)),
        opacities=np.array(FAINT_OPACITIES),
        **_from_2m(),
    )


def faint_pixels(scene: Scene, camera: Camera) -> list[tuple[int, int]]:
    """For each of faint's Splats, its centre and the pixels 0.6 of the way to where its alpha falls to 1/255, to the
    right and above: brighter than the tolerance, and lost by a quad that stops short of that reach. Then a corner's
    background."""
    view = (scene.positions - np.asarray(camera.eye)) @ camera.basis().T
    f = camera.focal()
    pixels = []
    for (x, y, d), scale, opacity in zip(view, scene.scales[:, 0], scene.opacities):
        centre = np.array([camera.width / 2 + f * x / d, camera.height / 2 - f * y / d])
        reach = min(3.0, np.sqrt(2.0 * np.log(max(255.0 * opacity, 1.0))))
        out = 0.6 * reach * scale * f / d
        for offset in ([0.0, 0.0], [out, 0.0], [0.0, -out]):
            px, py = np.rint(centre + offset).astype(int)
            pixels.append((int(px), int(py)))
    return pixels + [(8, 8)]


TEST_SCENES = {"one_splat": one_splat, "grid": grid, "stretched": stretched, "many": many, "overlap": overlap,
               "surround": surround, "faint": faint}

# Test scenes whose pixels to check are chosen for them, rather than from the render.
TEST_PIXELS = {"faint": faint_pixels}

# Test scenes cut into Chunks smaller than the default, so that there are several to cull.
TEST_CHUNK_SIZES = {"surround": 64}

# What a Test scene's Scene info has besides its title and CC0 licence: many is written as --no-licence writes it,
# and overlap with an attribution long enough to wrap, over two lines of its own, holding characters xsdk's font
# lacks (a CJK character and an emoji), which the Viewer shows as "?".
TEST_INFO = {
    "many": {"licence": None},
    "overlap": {"attribution": "\u6771\u4eac \U0001F984 Three stacks of Splats, red over green over blue, made by "
                               "XenoSplat's Test scene maker to check that the sort draws the nearest Splat last, "
                               "whichever way the camera looks at them.\n"
                               "Free to use for anything, with or without this line."},
}

# Test scenes are the same bytes every run, so the date they record as converted is fixed: the day Scene info began.
CONVERTED = date(2026, 12, 13)


def _chunks_offset(good: bytes) -> int:
    """Where a Scene file's Chunks start, from the Scene info's length in its header."""
    return chunks_offset(int(np.frombuffer(good, HEADER, count=1)[0]["info_bytes"]))


# Broken Scene files, each the one-Splat Scene file damaged in one way, so that the title's load failures can be run.
BROKEN_SCENE_FILES = {
    "broken_magic": lambda good: b"XSPX" + good[4:],
    "broken_version": lambda good: good[:4] + (2).to_bytes(4, "big") + good[8:],
    # Cut halfway through the last Splat, as a copy that stopped early would leave it.
    "broken_truncated": lambda good: good[:-8],
    # The header counts two Splats, still one Chunk, where the file holds one.
    "broken_sizes": lambda good: good[:8] + (2).to_bytes(4, "big") + good[12:],
    # The same Scene in the layout before Scene info, which readers no longer take: no length, no text.
    "broken_layout": lambda good: good[:20] + bytes(4) + good[24:80] + good[_chunks_offset(good):],
    # Scene info said to be 4000 bytes, running far past the file's end.
    "broken_info": lambda good: good[:20] + (4000).to_bytes(4, "big") + good[24:],
}


def write_test_scenes(out_dir: Path) -> list[Path]:
    """Writes each Test scene as a training .ply, through the .ply reader as a Scene file, and that Scene file's
    Reference render from its Start camera as an expected-pixels file; then each broken Scene file."""
    out_dir = Path(out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    written = []
    for name, make in TEST_SCENES.items():
        scene = make()
        ply_path = out_dir / f"{name}.ply"
        write_ply(scene, ply_path)
        # The .ply carries no Start camera or background; those belong to the Test scene.
        from_ply = replace(read_ply(ply_path), start_position=scene.start_position,
                           start_target=scene.start_target, background=scene.background,
                           info=for_scene(ply_path, {"title": f"Test scene {name}", "licence": "CC0 1.0",
                                                     **TEST_INFO.get(name, {})}, CONVERTED))
        xsplat_path = out_dir / f"{name}.xsplat"
        write_scene_file(from_ply, xsplat_path, TEST_CHUNK_SIZES.get(name, DEFAULT_CHUNK_SIZE))
        # Rendered from the Scene file, so that the pixels expected are those of the values the console reads.
        stored = read_scene_file(xsplat_path)
        pixels_path = out_dir / f"{name}.pixels"
        camera = Camera.start(stored)
        chosen = TEST_PIXELS[name](stored, camera) if name in TEST_PIXELS else None
        write_expected_pixels(reference_pixels(stored, camera, chosen), pixels_path)
        written += [ply_path, xsplat_path, pixels_path]
    good = (out_dir / "one_splat.xsplat").read_bytes()
    for name, damage in BROKEN_SCENE_FILES.items():
        path = out_dir / f"{name}.xsplat"
        path.write_bytes(damage(good))
        written.append(path)
    return written
