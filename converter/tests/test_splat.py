import struct

import numpy as np
import pytest

from splatconv.ply import SourceError
from splatconv.splat import read_splat


def _record(position, scale, rgba, rotation_bytes):
    """One antimatter15 .splat record: position and scale as little-endian float32, then R, G, B, A and the rotation
    (w, x, y, z) as bytes."""
    return struct.pack("<6f", *position, *scale) + bytes(rgba) + bytes(rotation_bytes)


def test_splat_records_are_read_as_plain_values(tmp_path):
    # Colour and opacity are q / 255; scales are already linear; rotation bytes are (q - 128) / 128, then normalised:
    # (255, 128, 128, 128) is the identity, and (128, 128, 128, 0) is -1 about Z, 180° about Z.
    (tmp_path / "s.splat").write_bytes(
        _record((1, 2, 3), (0.5, 0.25, 2.0), (255, 0, 51, 128), (255, 128, 128, 128))
        + _record((-1, 0, 0.5), (0.01, 0.01, 0.01), (0, 255, 0, 255), (128, 128, 128, 0)))

    scene = read_splat(tmp_path / "s.splat")

    assert len(scene) == 2
    np.testing.assert_allclose(scene.positions, [[1, 2, 3], [-1, 0, 0.5]])
    np.testing.assert_allclose(scene.scales, [[0.5, 0.25, 2.0], [0.01, 0.01, 0.01]], rtol=1e-6)
    np.testing.assert_allclose(scene.colours, [[1.0, 0.0, 0.2], [0.0, 1.0, 0.0]])
    np.testing.assert_allclose(scene.opacities, [128 / 255, 1.0])
    np.testing.assert_allclose(scene.rotations, [[1, 0, 0, 0], [0, 0, 0, -1]])


@pytest.mark.parametrize("data, reason", [
    (_record((0, 0, 0), (1, 1, 1), (0, 0, 0, 255), (255, 128, 128, 128)) * 2 + bytes(5),
     "69 bytes isn't a whole number of 32-byte Splats"),
    (b"", "no Splats"),
    (_record((0, 0, 0), (1, 1, 1), (0, 0, 0, 255), (255, 128, 128, 128))
     + _record((0, 0, 0), (1, 1, 1), (0, 0, 0, 255), (128, 128, 128, 128)), "Splat 1 has a zero rotation"),
], ids=["truncated", "empty", "zero rotation"])
def test_a_broken_splat_file_is_refused_with_its_reason(tmp_path, data, reason):
    (tmp_path / "s.splat").write_bytes(data)

    with pytest.raises(SourceError, match=reason):
        read_splat(tmp_path / "s.splat")
