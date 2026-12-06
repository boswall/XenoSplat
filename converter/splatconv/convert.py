"""Converting a Source into a Scene file: turning it Y up, ordering it into Chunks, writing it, and measuring what
quantisation cost."""

from dataclasses import dataclass, replace
from pathlib import Path

import numpy as np

from splatconv.camera import FOV_Y, Camera
from splatconv.ply import SourceError, read_ply
from splatconv.render import render
from splatconv.scene import Scene
from splatconv.scene_file import DEFAULT_CHUNK_SIZE, read_scene_file, write_scene_file

# The turn that brings each axis a Source may call up to +Y, as a unit quaternion (w, x, y, z). A Y-down Source turns
# 180° about Z, as superspl.at's viewer turns a trainer's .ply.
_S = np.sqrt(0.5)
UP_TURNS = {
    "+y": np.array([1.0, 0.0, 0.0, 0.0]),
    "-y": np.array([0.0, 0.0, 0.0, 1.0]),
    "+z": np.array([_S, -_S, 0.0, 0.0]),  # -90° about X
    "-z": np.array([_S, _S, 0.0, 0.0]),  # +90° about X
    "+x": np.array([_S, 0.0, 0.0, _S]),  # +90° about Z
    "-x": np.array([_S, 0.0, 0.0, -_S]),  # -90° about Z
}
DEFAULT_UP = "-y"

# The Start camera looks at the bounds' centre from this direction (in front, 19° above level), from far enough away
# that the sphere around the bounds just fills the frame's height: radius / sin(30°), outside the bounds.
_START_DIRECTION = np.array([0.0, 0.35, 1.0]) / np.linalg.norm([0.0, 0.35, 1.0])
_START_DISTANCE = 1.0 / np.sin(np.radians(FOV_Y / 2))
_MIN_RADIUS = 1e-3  # metres, so that a Scene of one point still gets a camera away from it


def _multiply(a: np.ndarray, b: np.ndarray) -> np.ndarray:
    """Quaternion products a b, (w, x, y, z), broadcasting over leading axes."""
    aw, av = a[..., :1], a[..., 1:]
    bw, bv = b[..., :1], b[..., 1:]
    return np.concatenate([aw * bw - np.sum(av * bv, axis=-1, keepdims=True),
                           aw * bv + bw * av + np.cross(av, bv)], axis=-1)


def _matrix(q: np.ndarray) -> np.ndarray:
    w, x, y, z = q
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)],
                     [2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)],
                     [2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)]])


def turn(scene: Scene, q: np.ndarray) -> Scene:
    """The Scene turned about the origin by the unit quaternion q: positions and each Splat's own rotation."""
    return replace(scene, positions=scene.positions @ _matrix(q).T,
                   rotations=_multiply(q, scene.rotations))


def with_start_camera(scene: Scene) -> Scene:
    """The Scene with a Start camera outside its bounds, looking at their centre, every Splat in view."""
    lo, hi = scene.positions.min(axis=0), scene.positions.max(axis=0)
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
    lo, hi = scene.positions.min(axis=0), scene.positions.max(axis=0)
    cells = np.divide(scene.positions - lo, hi - lo, out=np.zeros_like(scene.positions), where=hi > lo)
    cells = np.minimum(cells * 2 ** 21, 2 ** 21 - 1).astype(np.uint64)
    code = _spread(cells[:, 0]) | (_spread(cells[:, 1]) << np.uint64(1)) | (_spread(cells[:, 2]) << np.uint64(2))
    return _take(scene, np.argsort(code, kind="stable"))


def _take(scene: Scene, rows: np.ndarray) -> Scene:
    """The Scene with only the Splats rows picks, in that order."""
    return replace(scene, positions=scene.positions[rows], scales=scene.scales[rows], rotations=scene.rotations[rows],
                   colours=scene.colours[rows], opacities=scene.opacities[rows])


def drawable(scene: Scene) -> Scene:
    """The Scene without Splats too faint to draw: opacity stored as 0 (under 0.5/255), where any alpha would fall
    under the 1/255 that is never drawn."""
    keep = np.nonzero(np.round(np.clip(scene.opacities, 0.0, 1.0) * 255.0) >= 1)[0]
    if len(keep) == 0:
        raise SourceError("every Splat is too faint to draw (opacity under 0.5/255)")
    return _take(scene, keep)


def psnr(a: np.ndarray, b: np.ndarray) -> float:
    """Peak signal-to-noise ratio of two 8-bit frames, dB; infinite when they're the same."""
    mse = np.mean((a.astype(np.float64) - b.astype(np.float64)) ** 2)
    return float("inf") if mse == 0 else float(10 * np.log10(255.0 ** 2 / mse))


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
    dropped: int = 0

    def __str__(self) -> str:
        return (f"{self.path}: {_count(self.splat_count, 'Splat')} in {_count(self.chunk_count, 'Chunk')}, "
                f"{self.file_size:,} bytes\n"
                f"dropped {_count(self.dropped, 'Splat')} too faint to draw\n"
                f"PSNR {self.psnr:.1f} dB at the Start camera, against the Source's values before quantisation")


def _about(axis: int, degrees: float) -> np.ndarray:
    q = np.zeros(4)
    q[0] = np.cos(np.radians(degrees) / 2)
    q[1 + axis] = np.sin(np.radians(degrees) / 2)
    return q


def convert(source: Path, out: Path, up: str = DEFAULT_UP, rotate=(0.0, 0.0, 0.0),
            background=(0.0, 0.0, 0.0), chunk_size: int = DEFAULT_CHUNK_SIZE) -> Report:
    """Reads a Source, turns it Y up and then by rotate (degrees about X, then Y, then Z), and writes it as a Scene
    file over the background given (R, G, B in display space, 0 to 1), in Chunks of chunk_size Splats."""
    q = UP_TURNS[up]
    for axis, degrees in enumerate(rotate):
        q = _multiply(_about(axis, degrees), q)
    read = read_ply(source)
    scene = drawable(read)
    scene = in_morton_order(with_start_camera(turn(scene, q)))
    scene = replace(scene, background=np.asarray(background, np.float64))
    write_scene_file(scene, out, chunk_size)
    stored = read_scene_file(out)
    camera = Camera.start(stored)
    return Report(path=Path(out), splat_count=len(stored), chunk_count=-(-len(stored) // chunk_size),
                  file_size=Path(out).stat().st_size, psnr=psnr(render(scene, camera)[0], render(stored, camera)[0]),
                  dropped=len(read) - len(scene))
