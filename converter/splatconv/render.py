"""Reference renders: a Scene drawn on the PC exactly as the viewer's model draws it, and the expected-pixels files
that carry the result to the console's checks. The model and the file's layout are in FORMAT.md beside this package.
"""

from dataclasses import dataclass, field
from pathlib import Path

import numpy as np

from splatconv.scene import Scene

FRAME_WIDTH = 1280
FRAME_HEIGHT = 720
FOV_Y = 60.0  # degrees, vertical
NEAR = 0.01
FAR = 1000.0
TOLERANCE = 4  # out of 255, per channel
DILATION = 0.3  # px², added to the 2D covariance's diagonal
CUTOFF = 3.0  # standard deviations along each of the ellipse's axes
ALPHA_MIN = 1.0 / 255.0
EDGE_SIGMAS = 2.0  # where an "edge" pixel is chosen, along each of a Splat's axes
MAX_CHOSEN_SPLATS = 32

PIXELS_MAGIC = b"XPIX"
PIXELS_VERSION = 1
PIXELS_HEADER = np.dtype([
    ("magic", "S4"), ("version", ">u4"), ("width", ">u4"), ("height", ">u4"),
    ("eye", ">f4", 3), ("target", ">f4", 3),
    ("fov_y", ">f4"), ("near", ">f4"), ("far", ">f4"),
    ("tolerance", ">u4"), ("pixel_count", ">u4"), ("reserved", ">u4"),
])
PIXEL = np.dtype([("x", ">u2"), ("y", ">u2"), ("rgb", "u1", 3), ("reserved", "u1")])
assert PIXELS_HEADER.itemsize == 64 and PIXEL.itemsize == 8


@dataclass
class Camera:
    """A pinhole camera at eye looking at target, +Y up and no roll, square pixels centred on whole coordinates."""

    eye: np.ndarray
    target: np.ndarray
    fov_y: float = FOV_Y
    near: float = NEAR
    far: float = FAR
    width: int = FRAME_WIDTH
    height: int = FRAME_HEIGHT

    def basis(self) -> np.ndarray:
        """Rows right, up and forward, right-handed: view x, y and depth."""
        forward = np.asarray(self.target, np.float64) - np.asarray(self.eye, np.float64)
        forward /= np.linalg.norm(forward)
        right = np.cross(forward, [0.0, 1.0, 0.0])
        if np.linalg.norm(right) < 1e-9:
            raise ValueError("the camera looks straight up or down, so +Y can't be its up")
        right /= np.linalg.norm(right)
        return np.stack([right, np.cross(right, forward), forward])

    def focal(self) -> float:
        return self.height / 2.0 / np.tan(np.radians(self.fov_y) / 2.0)


@dataclass
class ExpectedPixel:
    x: int
    y: int
    rgb: tuple[int, int, int]


@dataclass
class ExpectedPixels:
    eye: np.ndarray
    target: np.ndarray
    fov_y: float
    near: float
    far: float
    width: int
    height: int
    tolerance: int
    pixels: list[ExpectedPixel] = field(default_factory=list)


@dataclass
class _Projected:
    """The Splats the camera sees, back to front: screen centres, ellipse axes (unit, rows) and their sigmas."""

    index: np.ndarray
    centres: np.ndarray
    axes: np.ndarray
    sigmas: np.ndarray


def _rotation_matrices(q: np.ndarray) -> np.ndarray:
    w, x, y, z = (q / np.linalg.norm(q, axis=1, keepdims=True)).T
    return np.stack([
        np.stack([1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)], axis=1),
        np.stack([2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)], axis=1),
        np.stack([2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)], axis=1),
    ], axis=1)


def _project(scene: Scene, camera: Camera) -> _Projected:
    basis = camera.basis()
    view = (np.asarray(scene.positions, np.float64) - np.asarray(camera.eye, np.float64)) @ basis.T
    depth = view[:, 2]
    keep = np.nonzero((depth > camera.near) & (depth < camera.far))[0]
    # Back to front by the centre's view depth; equal depths keep the Scene's order.
    keep = keep[np.argsort(-depth[keep], kind="stable")]
    view, depth = view[keep], depth[keep]
    f = camera.focal()
    centres = np.stack([camera.width / 2.0 + f * view[:, 0] / depth,
                        camera.height / 2.0 - f * view[:, 1] / depth], axis=1)

    # 3D covariance R S S^T R^T in view space, then the projection's Jacobian at the centre (screen y grows down).
    m = basis @ _rotation_matrices(np.asarray(scene.rotations, np.float64)[keep]) \
        * np.asarray(scene.scales, np.float64)[keep][:, None, :]
    cov3 = m @ np.transpose(m, (0, 2, 1))
    n = len(keep)
    jac = np.zeros((n, 2, 3))
    jac[:, 0, 0] = f / depth
    jac[:, 0, 2] = -f * view[:, 0] / depth ** 2
    jac[:, 1, 1] = -f / depth
    jac[:, 1, 2] = f * view[:, 1] / depth ** 2
    cov2 = jac @ cov3 @ np.transpose(jac, (0, 2, 1)) + DILATION * np.eye(2)
    variances, vectors = np.linalg.eigh(cov2)  # ascending: minor axis first
    return _Projected(keep, centres, np.transpose(vectors, (0, 2, 1)), np.sqrt(variances))


def render(scene: Scene, camera: Camera) -> tuple[np.ndarray, np.ndarray]:
    """Draws the Scene back to front over its background. Returns the frame (height, width, 3) as 8-bit colours, and
    how many Splats drew each pixel."""
    frame = np.empty((camera.height, camera.width, 3))
    frame[:] = np.asarray(scene.background, np.float64)
    drawn = np.zeros((camera.height, camera.width), np.int32)
    p = _project(scene, camera)
    colours = np.asarray(scene.colours, np.float64)
    opacities = np.asarray(scene.opacities, np.float64)
    for i, splat in enumerate(p.index):
        corners = p.centres[i] + np.array([[a, b] for a in (-1, 1) for b in (-1, 1)]) \
            @ (CUTOFF * p.sigmas[i][:, None] * p.axes[i])
        x0, y0 = np.maximum(np.ceil(corners.min(axis=0)), 0).astype(int)
        x1 = min(int(np.floor(corners[:, 0].max())), camera.width - 1)
        y1 = min(int(np.floor(corners[:, 1].max())), camera.height - 1)
        if x0 > x1 or y0 > y1:
            continue
        ys, xs = np.mgrid[y0:y1 + 1, x0:x1 + 1]
        offset = np.stack([xs - p.centres[i, 0], ys - p.centres[i, 1]], axis=-1)
        sig = offset @ p.axes[i].T / p.sigmas[i]  # standard deviations along each axis
        alpha = opacities[splat] * np.exp(-0.5 * np.sum(sig * sig, axis=-1))
        hit = np.all(np.abs(sig) <= CUTOFF, axis=-1) & (alpha >= ALPHA_MIN)
        a = np.where(hit, alpha, 0.0)[..., None]
        region = frame[y0:y1 + 1, x0:x1 + 1]
        region[:] = colours[splat] * a + region * (1.0 - a)
        drawn[y0:y1 + 1, x0:x1 + 1] += hit
    return np.floor(np.clip(frame, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8), drawn


def choose_pixels(scene: Scene, camera: Camera, drawn: np.ndarray) -> list[tuple[int, int]]:
    """Pixels worth checking: for up to MAX_CHOSEN_SPLATS Splats, spread through the Scene, the centre and a pixel
    EDGE_SIGMAS out along each axis; then whichever of the frame's corners, edge midpoints and centre no Splat drew."""
    p = _project(scene, camera)
    chosen: list[tuple[int, int]] = []

    def add(xy):
        x, y = int(np.floor(xy[0] + 0.5)), int(np.floor(xy[1] + 0.5))
        if 0 <= x < camera.width and 0 <= y < camera.height and (x, y) not in chosen:
            chosen.append((x, y))

    picks = np.argsort(p.index)  # the Scene's order
    if len(picks) > MAX_CHOSEN_SPLATS:
        picks = picks[np.linspace(0, len(picks) - 1, MAX_CHOSEN_SPLATS).round().astype(int)]
    for i in picks:
        add(p.centres[i])
        for axis in (1, 0):  # major, then minor
            add(p.centres[i] + EDGE_SIGMAS * p.sigmas[i, axis] * p.axes[i, axis])
    w, h, inset = camera.width, camera.height, 8
    for x, y in [(inset, inset), (w - 1 - inset, inset), (inset, h - 1 - inset), (w - 1 - inset, h - 1 - inset),
                 (w // 2, inset), (w // 2, h - 1 - inset), (inset, h // 2), (w - 1 - inset, h // 2), (w // 2, h // 2)]:
        if drawn[y, x] == 0:
            add((x, y))
    return chosen


def reference_pixels(scene: Scene, camera: Camera, pixels: list[tuple[int, int]] | None = None) -> ExpectedPixels:
    """Renders the Scene and gives the expected colours of the pixels named, or of choose_pixels' choice."""
    frame, drawn = render(scene, camera)
    if pixels is None:
        pixels = choose_pixels(scene, camera, drawn)
    for x, y in pixels:
        if not (0 <= x < camera.width and 0 <= y < camera.height):
            raise ValueError(f"pixel ({x}, {y}) is outside the {camera.width}x{camera.height} frame")
    return ExpectedPixels(
        eye=np.asarray(camera.eye, np.float64), target=np.asarray(camera.target, np.float64),
        fov_y=camera.fov_y, near=camera.near, far=camera.far, width=camera.width, height=camera.height,
        tolerance=TOLERANCE,
        pixels=[ExpectedPixel(x, y, tuple(int(c) for c in frame[y, x])) for x, y in pixels],
    )


def write_expected_pixels(expected: ExpectedPixels, path: Path) -> None:
    header = np.zeros(1, PIXELS_HEADER)
    header["magic"] = PIXELS_MAGIC
    header["version"] = PIXELS_VERSION
    header["width"] = expected.width
    header["height"] = expected.height
    header["eye"] = expected.eye
    header["target"] = expected.target
    header["fov_y"] = expected.fov_y
    header["near"] = expected.near
    header["far"] = expected.far
    header["tolerance"] = expected.tolerance
    header["pixel_count"] = len(expected.pixels)
    pixels = np.zeros(len(expected.pixels), PIXEL)
    for i, p in enumerate(expected.pixels):
        pixels[i] = (p.x, p.y, p.rgb, 0)
    Path(path).write_bytes(header.tobytes() + pixels.tobytes())


class ExpectedPixelsError(Exception):
    """An expected-pixels file that doesn't match the format."""


def read_expected_pixels(path: Path) -> ExpectedPixels:
    data = Path(path).read_bytes()
    if len(data) < PIXELS_HEADER.itemsize:
        raise ExpectedPixelsError(f"{path}: shorter than the header")
    h = np.frombuffer(data, PIXELS_HEADER, count=1)[0]
    if h["magic"] != PIXELS_MAGIC or h["version"] != PIXELS_VERSION:
        raise ExpectedPixelsError(f"{path}: not a version {PIXELS_VERSION} expected-pixels file")
    n = int(h["pixel_count"])
    if len(data) != PIXELS_HEADER.itemsize + n * PIXEL.itemsize:
        raise ExpectedPixelsError(f"{path}: {len(data)} bytes, the header says {n} pixels")
    pixels = np.frombuffer(data, PIXEL, count=n, offset=PIXELS_HEADER.itemsize)
    return ExpectedPixels(
        eye=h["eye"].astype(np.float64), target=h["target"].astype(np.float64),
        fov_y=float(h["fov_y"]), near=float(h["near"]), far=float(h["far"]),
        width=int(h["width"]), height=int(h["height"]), tolerance=int(h["tolerance"]),
        pixels=[ExpectedPixel(int(p["x"]), int(p["y"]), tuple(int(c) for c in p["rgb"])) for p in pixels],
    )
