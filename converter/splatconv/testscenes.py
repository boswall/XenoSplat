"""Test scenes: small synthetic Scenes, the same bytes every run, so the console's checks know what to expect."""

from dataclasses import replace
from pathlib import Path

import numpy as np

from splatconv.ply import read_ply, write_ply
from splatconv.camera import Camera
from splatconv.pixels_file import write_expected_pixels
from splatconv.render import reference_pixels
from splatconv.scene import Scene
from splatconv.scene_file import read_scene_file, write_scene_file


def one_splat() -> Scene:
    """One round Splat at the origin, seen from 2 m along +Z."""
    return Scene(
        positions=np.array([[0.0, 0.0, 0.0]]),
        scales=np.array([[0.1, 0.1, 0.1]]),
        rotations=np.array([[1.0, 0.0, 0.0, 0.0]]),
        colours=np.array([[1.0, 0.5, 0.25]]),
        opacities=np.array([0.8]),
        start_position=np.array([0.0, 0.0, 2.0]),
        start_target=np.array([0.0, 0.0, 0.0]),
        background=np.array([0.0, 0.0, 0.0]),
    )


TEST_SCENES = {"one_splat": one_splat}

# Broken Scene files, each the one-Splat Scene file damaged in one way, so that the title's load failures can be run.
BROKEN_SCENE_FILES = {
    "broken_magic": lambda good: b"XSPX" + good[4:],
    "broken_version": lambda good: good[:4] + (2).to_bytes(4, "big") + good[8:],
    # Cut halfway through the last Splat, as a copy that stopped early would leave it.
    "broken_truncated": lambda good: good[:-8],
    # The header counts two Splats, still one Chunk, where the file holds one.
    "broken_sizes": lambda good: good[:8] + (2).to_bytes(4, "big") + good[12:],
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
                           start_target=scene.start_target, background=scene.background)
        xsplat_path = out_dir / f"{name}.xsplat"
        write_scene_file(from_ply, xsplat_path)
        # Rendered from the Scene file, so that the pixels expected are those of the values the console reads.
        stored = read_scene_file(xsplat_path)
        pixels_path = out_dir / f"{name}.pixels"
        write_expected_pixels(reference_pixels(stored, Camera.start(stored)),
                              pixels_path)
        written += [ply_path, xsplat_path, pixels_path]
    good = (out_dir / "one_splat.xsplat").read_bytes()
    for name, damage in BROKEN_SCENE_FILES.items():
        path = out_dir / f"{name}.xsplat"
        path.write_bytes(damage(good))
        written.append(path)
    return written
