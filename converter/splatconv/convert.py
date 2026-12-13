"""Converting a Source into a Scene file: turning it Y up, ordering it into Chunks, writing it, and measuring what
quantisation cost."""

from dataclasses import dataclass, field, replace
from datetime import date
from pathlib import Path

import numpy as np

from splatconv import scene_info
from splatconv.camera import FOV_Y, Camera
from splatconv.ply import SourceError, read_ply
from splatconv.quaternion import about, matrices, multiply
from splatconv.render import render
from splatconv.scene import Scene
from splatconv.scene_file import DEFAULT_CHUNK_SIZE, read_scene_file, write_scene_file
from splatconv.splat import read_splat

# The turn that brings each axis a Source may call up to +Y, as a unit quaternion (w, x, y, z). A Y-down Source turns
# 180° about Z, as superspl.at's viewer turns a trainer's .ply.
_SIN_45 = np.sqrt(0.5)
UP_TURNS = {
    "+y": np.array([1.0, 0.0, 0.0, 0.0]),
    "-y": np.array([0.0, 0.0, 0.0, 1.0]),
    "+z": np.array([_SIN_45, -_SIN_45, 0.0, 0.0]),  # -90° about X
    "-z": np.array([_SIN_45, _SIN_45, 0.0, 0.0]),  # +90° about X
    "+x": np.array([_SIN_45, 0.0, 0.0, _SIN_45]),  # +90° about Z
    "-x": np.array([_SIN_45, 0.0, 0.0, -_SIN_45]),  # -90° about Z
}
DEFAULT_UP = "-y"

# The Start camera looks at the bounds' centre from this direction (in front, 19° above level), from far enough away
# that the sphere around the bounds just fills the frame's height: radius / sin(30°), outside the bounds.
_START_DIRECTION = np.array([0.0, 0.35, 1.0]) / np.linalg.norm([0.0, 0.35, 1.0])
_START_DISTANCE = 1.0 / np.sin(np.radians(FOV_Y / 2))
_MIN_RADIUS = 1e-3  # metres, so that a Scene of one point still gets a camera away from it


def turn(scene: Scene, q: np.ndarray) -> Scene:
    """The Scene turned about the origin by the unit quaternion q: positions and each Splat's own rotation."""
    return replace(scene, positions=scene.positions @ matrices(q).T,
                   rotations=multiply(q, scene.rotations))


def with_start_camera(scene: Scene) -> Scene:
    """The Scene with a Start camera outside its bounds, looking at their centre, every Splat in view."""
    lo, hi = scene.bounds()
    centre = (lo + hi) / 2
    radius = max(np.linalg.norm(hi - lo) / 2, _MIN_RADIUS)
    return replace(scene, start_position=centre + _START_DISTANCE * radius * _START_DIRECTION, start_target=centre)


def _spread(v: np.ndarray) -> np.ndarray:
    """21-bit integers with two zero bits put between each of their bits."""
    v = v.astype(np.uint64) & np.uint64(0x1FFFFF)
    for shift, mask in ((32, 0x1F00000000FFFF), (16, 0x1F0000FF0000FF), (8, 0x100F00F00F00F00F),
                        (4, 0x10C30C30C30C30C3), (2, 0x1249249249249249)):
        v = (v | (v << np.uint64(shift))) & np.uint64(mask)
    return v


def in_morton_order(scene: Scene) -> Scene:
    """The Scene's Splats sorted by the Morton code of their position in its bounds, 21 bits an axis, so that every
    Chunk cut from the sorted list is spatially compact."""
    lo, hi = scene.bounds()
    cells = np.divide(scene.positions - lo, hi - lo, out=np.zeros_like(scene.positions), where=hi > lo)
    cells = np.minimum(cells * 2 ** 21, 2 ** 21 - 1).astype(np.uint64)
    code = _spread(cells[:, 0]) | (_spread(cells[:, 1]) << np.uint64(1)) | (_spread(cells[:, 2]) << np.uint64(2))
    return scene.take(np.argsort(code, kind="stable"))


def drawable(scene: Scene) -> Scene:
    """The Scene without Splats too faint to draw: opacity stored as 0 (under 0.5/255), where any alpha would fall
    under the 1/255 that is never drawn."""
    keep = np.nonzero(np.round(np.clip(scene.opacities, 0.0, 1.0) * 255.0) >= 1)[0]
    if len(keep) == 0:
        raise SourceError("every Splat is too faint to draw (opacity under 0.5/255)")
    return scene.take(keep)


def read_source(path: Path) -> Scene:
    """Reads a Source: an antimatter15 .splat by its extension, else a training .ply."""
    return read_splat(path) if Path(path).suffix.lower() == ".splat" else read_ply(path)


def psnr(a: np.ndarray, b: np.ndarray) -> float:
    """Peak signal-to-noise ratio of two 8-bit frames, dB; infinite when they're the same."""
    mse = np.mean((a.astype(np.float64) - b.astype(np.float64)) ** 2)
    return float("inf") if mse == 0 else float(10 * np.log10(255.0 ** 2 / mse))


# What superspl.at's license.txt calls each field it gives, and the Scene info key it goes to. License URL joins the
# licence.
_LICENSE_TXT = {"Title": "title", "Author": "author", "Source": "source", "License": "licence"}


def read_license_txt(path: Path) -> dict[str, str]:
    """The Scene info a superspl.at license.txt gives: its Title, Author, Source, and License with its License URL.
    Other lines are ignored."""
    given = {}
    for line in Path(path).read_text(encoding="utf-8").splitlines():
        name, colon, value = line.partition(":")
        if colon and value.strip():
            given[name.strip()] = value.strip()
    info = {key: given[name] for name, key in _LICENSE_TXT.items() if name in given}
    if "License URL" in given:
        info["licence"] = f"{info['licence']}, {given['License URL']}" if "licence" in info else given["License URL"]
    return info


def _count(n: int, noun: str) -> str:
    return f"{n:,} {noun}{'' if n == 1 else 's'}"


@dataclass
class Report:
    """What convert wrote, and what quantisation cost: the PSNR of the Scene file's Reference render from its Start
    camera against the same render of the Scene's values before quantisation."""

    path: Path
    splat_count: int
    chunk_count: int
    file_size: int
    psnr: float
    dropped: int
    info: dict[str, str] = field(default_factory=dict)

    def __str__(self) -> str:
        # Each field on a line of its own; a value that runs over several lines continues indented.
        lines = "".join(f"\n  {key}: " + value.replace("\n", "\n    ") for key, value in self.info.items())
        return (f"{self.path}: {_count(self.splat_count, 'Splat')} in {_count(self.chunk_count, 'Chunk')}, "
                f"{self.file_size:,} bytes\n"
                f"dropped {_count(self.dropped, 'Splat')} too faint to draw\n"
                f"PSNR {self.psnr:.1f} dB at the Start camera, against the Source's values before quantisation\n"
                f"Scene info:{lines}")


def convert(source: Path, out: Path, up: str = DEFAULT_UP, rotate: tuple[float, float, float] = (0.0, 0.0, 0.0),
            background: tuple[float, float, float] = (0.0, 0.0, 0.0), chunk_size: int = DEFAULT_CHUNK_SIZE,
            info: dict[str, str] | None = None, no_licence: bool = False) -> Report:
    """Reads a Source, turns it Y up and then by rotate (degrees about X, then Y, then Z), and writes it as a Scene
    file over the background given (R, G, B in display space, 0 to 1), in Chunks of chunk_size Splats, with the Scene
    info given (title, author, source, licence, attribution) and the converter's own. Refuses a Scene with no licence
    unless no_licence."""
    if up not in UP_TURNS:
        raise ValueError(f"up is one of {', '.join(sorted(UP_TURNS))}, not {up!r}")
    info = scene_info.for_scene(source, info or {}, date.today())
    if "licence" not in info and not no_licence:
        raise ValueError("no licence: give one with --info or --licence, or pass --no-licence to write the Scene "
                         "without one")
    scene_info.encode(info)  # over 4 KB fails here, before the Source is read
    q = UP_TURNS[up]
    for axis, degrees in zip(np.eye(3), rotate):
        q = multiply(about(axis, degrees), q)
    source_scene = read_source(source)
    scene = drawable(source_scene)
    scene = in_morton_order(with_start_camera(turn(scene, q)))
    scene = replace(scene, background=np.asarray(background, np.float64), info=info)
    write_scene_file(scene, out, chunk_size)
    stored = read_scene_file(out)
    camera = Camera.start(stored)
    return Report(path=Path(out), splat_count=len(stored), chunk_count=-(-len(stored) // chunk_size),
                  file_size=Path(out).stat().st_size, psnr=psnr(render(scene, camera)[0], render(stored, camera)[0]),
                  dropped=len(source_scene) - len(scene), info=stored.info)
