"""Reference renders: a Scene drawn on the PC by the same drawing rules as the viewer (FORMAT.md, "Drawing rules"), cut
down to the pixels the console's checks read back."""

from dataclasses import dataclass

import numpy as np

from splatconv.camera import Camera
from splatconv.pixels_file import ExpectedPixel, ExpectedPixels
from splatconv.scene import Scene

TOLERANCE = 4  # out of 255, per channel
DILATION = 0.3  # px², added to the 2D covariance's diagonal
CUTOFF = 3.0  # standard deviations along each of the ellipse's axes
ALPHA_MIN = 1.0 / 255.0
FRUSTUM_MARGIN = 1.3  # how far past the frame's edges, as a multiple of its half-extent, a Splat's centre may lie
EDGE_SIGMAS = 2.0  # where an "edge" pixel is chosen, along each of a Splat's axes
MAX_CHOSEN_SPLATS = 32
BACKGROUND_INSET = 8  # px in from the frame's edges, where background pixels are looked for


@dataclass
class _Projected:
    """The Splats the camera sees, back to front: their indices in the Scene, screen centres, ellipse axes (unit
    vectors as rows, minor first) and the standard deviation along each."""

    index: np.ndarray
    centres: np.ndarray
    axes: np.ndarray
    sigmas: np.ndarray


def _rotation_matrices(q: np.ndarray) -> np.ndarray:
    """3x3 rotation matrices from unit quaternions (w, x, y, z)."""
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
    f = camera.focal()
    # Centred between the planes and inside the frustum widened FRUSTUM_MARGIN times, so that a Splat just off the
    # frame still reaches into it while one far off to the side, which the Jacobian blows up near the eye, isn't drawn.
    with np.errstate(divide="ignore", invalid="ignore"):
        inside = (np.abs(view[:, 0] / depth) <= FRUSTUM_MARGIN * camera.width / 2.0 / f) \
            & (np.abs(view[:, 1] / depth) <= FRUSTUM_MARGIN * camera.height / 2.0 / f)
    keep = np.nonzero((depth > camera.near) & (depth < camera.far) & inside)[0]
    # Back to front by the centre's view depth; equal depths keep the Scene's order.
    keep = keep[np.argsort(-depth[keep], kind="stable")]
    view, depth = view[keep], depth[keep]
    centres = np.stack([camera.width / 2.0 + f * view[:, 0] / depth,
                        camera.height / 2.0 - f * view[:, 1] / depth], axis=1)

    # 3D covariance R S S^T R^T in view space, then the projection's Jacobian at the centre (screen y grows down).
    view_rs = basis @ _rotation_matrices(np.asarray(scene.rotations, np.float64)[keep]) \
        * np.asarray(scene.scales, np.float64)[keep][:, None, :]
    cov3 = view_rs @ np.transpose(view_rs, (0, 2, 1))
    jac = np.zeros((len(keep), 2, 3))
    jac[:, 0, 0] = f / depth
    jac[:, 0, 2] = -f * view[:, 0] / depth ** 2
    jac[:, 1, 1] = -f / depth
    jac[:, 1, 2] = f * view[:, 1] / depth ** 2
    cov2 = jac @ cov3 @ np.transpose(jac, (0, 2, 1)) + DILATION * np.eye(2)
    variances, vectors = np.linalg.eigh(cov2)  # ascending: minor axis first
    return _Projected(keep, centres, np.transpose(vectors, (0, 2, 1)), np.sqrt(variances))


def _draw(scene: Scene, camera: Camera, projected: _Projected) -> tuple[np.ndarray, np.ndarray]:
    frame = np.empty((camera.height, camera.width, 3))
    frame[:] = np.asarray(scene.background, np.float64)
    drawn = np.zeros((camera.height, camera.width), np.int32)
    colours = np.asarray(scene.colours, np.float64)
    opacities = np.asarray(scene.opacities, np.float64)
    quad = np.array([[-1, -1], [-1, 1], [1, -1], [1, 1]]) * CUTOFF
    for i, splat in enumerate(projected.index):
        axes, sigmas, centre = projected.axes[i], projected.sigmas[i], projected.centres[i]
        corners = centre + quad @ (sigmas[:, None] * axes)
        x0, y0 = np.maximum(np.ceil(corners.min(axis=0)), 0).astype(int)
        x1 = min(int(np.floor(corners[:, 0].max())), camera.width - 1)
        y1 = min(int(np.floor(corners[:, 1].max())), camera.height - 1)
        if x0 > x1 or y0 > y1:
            continue
        ys, xs = np.mgrid[y0:y1 + 1, x0:x1 + 1]
        offset = np.stack([xs - centre[0], ys - centre[1]], axis=-1)
        in_sigmas = offset @ axes.T / sigmas  # the offset in standard deviations along each axis
        alpha = opacities[splat] * np.exp(-0.5 * np.sum(in_sigmas * in_sigmas, axis=-1))
        hit = np.all(np.abs(in_sigmas) <= CUTOFF, axis=-1) & (alpha >= ALPHA_MIN)
        alpha = np.where(hit, alpha, 0.0)[..., None]
        region = frame[y0:y1 + 1, x0:x1 + 1]
        region[:] = colours[splat] * alpha + region * (1.0 - alpha)
        drawn[y0:y1 + 1, x0:x1 + 1] += hit
    return np.floor(np.clip(frame, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8), drawn


def render(scene: Scene, camera: Camera) -> tuple[np.ndarray, np.ndarray]:
    """Draws the Scene back to front over its background. Returns the frame (height, width, 3) as 8-bit colours, and
    how many Splats drew each pixel."""
    return _draw(scene, camera, _project(scene, camera))


def _choose_pixels(camera: Camera, projected: _Projected, drawn: np.ndarray) -> list[tuple[int, int]]:
    """For up to MAX_CHOSEN_SPLATS Splats spread through the Scene, the centre and a pixel EDGE_SIGMAS out along each
    axis; then whichever of the frame's corners, edge midpoints and centre no Splat drew."""
    chosen: list[tuple[int, int]] = []

    def add(xy):
        x, y = int(np.floor(xy[0] + 0.5)), int(np.floor(xy[1] + 0.5))
        if 0 <= x < camera.width and 0 <= y < camera.height and (x, y) not in chosen:
            chosen.append((x, y))

    picks = np.argsort(projected.index)  # the Scene's order
    if len(picks) > MAX_CHOSEN_SPLATS:
        picks = picks[np.linspace(0, len(picks) - 1, MAX_CHOSEN_SPLATS).round().astype(int)]
    for i in picks:
        add(projected.centres[i])
        for axis in (1, 0):  # major, then minor
            add(projected.centres[i] + EDGE_SIGMAS * projected.sigmas[i, axis] * projected.axes[i, axis])
    w, h, inset = camera.width, camera.height, BACKGROUND_INSET
    for x, y in [(inset, inset), (w - 1 - inset, inset), (inset, h - 1 - inset), (w - 1 - inset, h - 1 - inset),
                 (w // 2, inset), (w // 2, h - 1 - inset), (inset, h // 2), (w - 1 - inset, h // 2), (w // 2, h // 2)]:
        if drawn[y, x] == 0:
            add((x, y))
    return chosen


def reference_pixels(scene: Scene, camera: Camera, pixels: list[tuple[int, int]] | None = None) -> ExpectedPixels:
    """Renders the Scene and gives the expected colours of the pixels named, or of pixels chosen from the render: the
    centre and edges of some Splats, and background the frame shows."""
    projected = _project(scene, camera)
    frame, drawn = _draw(scene, camera, projected)
    if pixels is None:
        pixels = _choose_pixels(camera, projected, drawn)
    for x, y in pixels:
        if not (0 <= x < camera.width and 0 <= y < camera.height):
            raise ValueError(f"pixel ({x}, {y}) is outside the {camera.width}x{camera.height} frame")
    return ExpectedPixels(camera=camera, tolerance=TOLERANCE,
                          pixels=[ExpectedPixel(x, y, tuple(int(c) for c in frame[y, x])) for x, y in pixels])
