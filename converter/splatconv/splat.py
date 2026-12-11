"""antimatter15 .splat Sources: 32 bytes a Splat, little-endian, no header and no view-dependent colour."""

from pathlib import Path

import numpy as np

from splatconv.ply import SourceError, unit_rotations
from splatconv.scene import Scene

# Position and scale (linear) as float32, then R, G, B, opacity as bytes (q / 255), then the rotation's w, x, y, z as
# bytes ((q - 128) / 128).
RECORD = np.dtype([("position", "<f4", 3), ("scale", "<f4", 3), ("rgba", "u1", 4), ("rotation", "u1", 4)])


def read_splat(path: Path) -> Scene:
    """Reads a .splat: its colours, opacities and scales are already plain values; its rotations are normalised."""
    data = Path(path).read_bytes()
    if len(data) % RECORD.itemsize:
        raise SourceError(f"{path}: truncated: {len(data)} bytes isn't a whole number of {RECORD.itemsize}-byte Splats")
    if not data:
        raise SourceError(f"{path}: no Splats")
    v = np.frombuffer(data, dtype=RECORD)
    rotations = unit_rotations(path, (v["rotation"].astype(np.float64) - 128.0) / 128.0)
    rgba = v["rgba"].astype(np.float64) / 255.0
    return Scene(
        positions=v["position"].astype(np.float64),
        scales=v["scale"].astype(np.float64),
        rotations=rotations,
        colours=rgba[:, :3],
        opacities=rgba[:, 3],
    )
