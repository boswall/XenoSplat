import numpy as np
import pytest

from splatconv.ply import SourceError, read_ply


def _training_ply(path, names, rows, fmt="binary_little_endian"):
    order = "<" if fmt == "binary_little_endian" else ">"
    header = f"ply\nformat {fmt} 1.0\ncomment written by a trainer\nelement vertex {len(rows)}\n"
    header += "".join(f"property float {n}\n" for n in names) + "end_header\n"
    body = np.array(rows, dtype=order + "f4").tobytes()
    path.write_bytes(header.encode() + body)


TRAINING = ["x", "y", "z", "nx", "ny", "nz", "f_dc_0", "f_dc_1", "f_dc_2", "f_rest_0", "f_rest_1",
            "opacity", "scale_0", "scale_1", "scale_2", "rot_0", "rot_1", "rot_2", "rot_3"]


@pytest.mark.parametrize("fmt", ["binary_little_endian", "binary_big_endian"])
def test_training_ply_is_read_as_plain_values(tmp_path, fmt):
    # f_dc 0 -> colour 0.5; f_dc 1.7724539 (0.5 / SH_C0) -> 1.0; logit 0 -> opacity 0.5; log scale 0 -> 1.0;
    # rotation (2, 0, 0, 0) -> identity once normalised. f_rest is dropped.
    row = [1, 2, 3, 0, 0, 0, 0.0, 1.7724539, -1.7724539, 9, 9, 0.0, 0.0, np.log(0.5), np.log(2.0), 2, 0, 0, 0]
    _training_ply(tmp_path / "s.ply", TRAINING, [row], fmt)

    scene = read_ply(tmp_path / "s.ply")

    assert len(scene) == 1
    np.testing.assert_allclose(scene.positions[0], [1, 2, 3])
    np.testing.assert_allclose(scene.colours[0], [0.5, 1.0, 0.0], atol=1e-6)
    np.testing.assert_allclose(scene.opacities[0], 0.5)
    np.testing.assert_allclose(scene.scales[0], [1.0, 0.5, 2.0], rtol=1e-6)
    np.testing.assert_allclose(scene.rotations[0], [1, 0, 0, 0])


def test_ply_missing_required_properties_names_them(tmp_path):
    names = [n for n in TRAINING if n not in ("opacity", "rot_3")]
    _training_ply(tmp_path / "s.ply", names, [[0.0] * len(names)])

    with pytest.raises(SourceError, match=r"opacity \(or opacity_linear\), rot_3"):
        read_ply(tmp_path / "s.ply")


def test_truncated_ply_is_refused(tmp_path):
    _training_ply(tmp_path / "s.ply", TRAINING, [[0.0] * len(TRAINING)] * 2)
    data = (tmp_path / "s.ply").read_bytes()
    (tmp_path / "s.ply").write_bytes(data[:-4])

    with pytest.raises(SourceError, match="truncated"):
        read_ply(tmp_path / "s.ply")


def test_ply_with_a_zero_rotation_is_refused(tmp_path):
    row = [0.0] * len(TRAINING)
    _training_ply(tmp_path / "s.ply", TRAINING, [row])

    with pytest.raises(SourceError, match="Splat 0 has a zero rotation"):
        read_ply(tmp_path / "s.ply")


def test_ply_with_linear_opacity_takes_it_as_it_is_clamped_to_one(tmp_path):
    # Some exporters (superspl.at's among them) write opacity_linear, already 0 to 1, in place of the logit opacity;
    # a few of their values run past 1.
    names = [n if n != "opacity" else "opacity_linear" for n in TRAINING]
    rows = [[0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, o, 0, 0, 0, 1, 0, 0, 0] for o in (0.25, 1.56)]
    _training_ply(tmp_path / "s.ply", names, rows)

    scene = read_ply(tmp_path / "s.ply")

    np.testing.assert_allclose(scene.opacities, [0.25, 1.0])
