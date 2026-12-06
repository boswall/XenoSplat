import numpy as np
import pytest

from splatconv.cli import main
from splatconv.scene_file import CHUNK, HEADER, SPLAT, SceneFileError, read_scene_file


def test_one_splat_test_scene_reads_back_as_written(tmp_path):
    assert main(["testscenes", "-o", str(tmp_path)]) == 0

    scene = read_scene_file(tmp_path / "one_splat.xsplat")

    assert len(scene) == 1
    np.testing.assert_allclose(scene.positions[0], [0.0, 0.0, 0.0], atol=1e-6)
    np.testing.assert_allclose(scene.scales[0], [0.1, 0.1, 0.1], rtol=1e-5)
    assert abs(abs(scene.rotations[0] @ [1.0, 0.0, 0.0, 0.0]) - 1.0) < 1e-3
    np.testing.assert_allclose(scene.colours[0], [1.0, 0.5, 0.25], atol=0.5 / 255)
    np.testing.assert_allclose(scene.opacities[0], 0.8, atol=0.5 / 255)
    np.testing.assert_allclose(scene.start_position, [0.0, 0.0, 2.0])
    np.testing.assert_allclose(scene.start_target, [0.0, 0.0, 0.0])
    np.testing.assert_allclose(scene.background, [0.0, 0.0, 0.0])


def test_one_splat_scene_file_is_big_endian_at_the_format_specs_offsets(tmp_path):
    main(["testscenes", "-o", str(tmp_path)])
    data = (tmp_path / "one_splat.xsplat").read_bytes()

    # Expected bytes worked out by hand from FORMAT.md.
    assert len(data) == 80 + 48 + 16
    assert data[0:4] == b"XSPL"
    assert data[4:8] == bytes.fromhex("00000001")  # version
    assert data[8:12] == bytes.fromhex("00000001")  # splat_count
    assert data[12:16] == bytes.fromhex("00000001")  # chunk_count
    assert data[16:20] == bytes.fromhex("00002000")  # chunk_size 8192
    assert data[24:36] == bytes.fromhex("00000000 00000000 40000000")  # start_position (0, 0, 2.0f)
    assert data[48:52] == bytes.fromhex("00000000")  # black background
    # Chunk 0
    assert data[80 + 24:80 + 32] == bytes.fromhex("00000000 00000001")  # first_splat, splat_count
    assert data[80 + 32:80 + 36] == bytes.fromhex("c0135d8e")  # log_scale_min = ln(0.1) as f32
    # Splat 0
    splat = data[128:144]
    assert splat[0:9] == bytes(9)  # position and scale at the bottom of empty ranges
    assert splat[9:12] == bytes.fromhex("102040")  # identity: largest is w, the others 0 -> q = 64
    assert splat[12:16] == bytes([255, 128, 64, 204])  # colour (1, 0.5, 0.25), opacity 0.8


def test_test_scenes_are_the_same_bytes_every_run(tmp_path):
    main(["testscenes", "-o", str(tmp_path / "a")])
    main(["testscenes", "-o", str(tmp_path / "b")])

    names = sorted(p.name for p in (tmp_path / "a").iterdir())
    assert names == sorted(p.name for p in (tmp_path / "b").iterdir())
    assert "one_splat.ply" in names and "one_splat.xsplat" in names
    for name in names:
        assert (tmp_path / "a" / name).read_bytes() == (tmp_path / "b" / name).read_bytes(), name


def _broken(tmp_path, name):
    """The one-Splat Scene file's bytes, the broken Scene file's, and the broken one's path."""
    main(["testscenes", "-o", str(tmp_path)])
    good = (tmp_path / "one_splat.xsplat").read_bytes()
    return good, (tmp_path / f"{name}.xsplat").read_bytes(), tmp_path / f"{name}.xsplat"


def test_broken_magic_differs_from_the_good_file_only_in_its_magic(tmp_path):
    good, broken, path = _broken(tmp_path, "broken_magic")

    assert len(broken) == len(good) and broken[4:] == good[4:]
    assert broken[0:4] != b"XSPL"
    with pytest.raises(SceneFileError, match="wrong magic"):
        read_scene_file(path)


def test_broken_version_differs_from_the_good_file_only_in_its_version(tmp_path):
    good, broken, path = _broken(tmp_path, "broken_version")

    assert len(broken) == len(good) and broken[:4] == good[:4] and broken[8:] == good[8:]
    assert broken[4:8] == bytes.fromhex("00000002")
    with pytest.raises(SceneFileError, match="version 2, expected 1"):
        read_scene_file(path)


def test_broken_truncated_is_the_good_file_cut_short_in_its_splats(tmp_path):
    good, broken, path = _broken(tmp_path, "broken_truncated")

    assert HEADER.itemsize + CHUNK.itemsize < len(broken) < len(good) and good.startswith(broken)
    with pytest.raises(SceneFileError, match=f"{len(broken)} bytes, the header says {len(good)}"):
        read_scene_file(path)


def test_broken_sizes_claims_more_splats_than_the_file_holds(tmp_path):
    good, broken, path = _broken(tmp_path, "broken_sizes")

    assert len(broken) == len(good) and broken[:8] == good[:8] and broken[12:] == good[12:]
    assert broken[8:12] == bytes.fromhex("00000002")  # splat_count 2, still one Chunk of 8192
    with pytest.raises(SceneFileError, match=f"{len(good)} bytes, the header says {len(good) + SPLAT.itemsize}"):
        read_scene_file(path)
