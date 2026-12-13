import numpy as np
import pytest

from splatconv.scene import Scene
from splatconv.scene_file import SceneFileError, read_scene_file, write_scene_file


def _random_scene(n, seed=1):
    rng = np.random.default_rng(seed)
    rotations = rng.normal(size=(n, 4))
    return Scene(
        positions=rng.uniform(-5, 5, size=(n, 3)),
        scales=np.exp(rng.uniform(np.log(0.001), np.log(0.5), size=(n, 3))),
        rotations=rotations / np.linalg.norm(rotations, axis=1, keepdims=True),
        colours=rng.uniform(0, 1, size=(n, 3)),
        opacities=rng.uniform(0, 1, size=n),
        start_position=np.array([1.0, 2.0, 3.0]),
        start_target=np.array([-1.0, 0.5, 0.0]),
        background=np.array([1.0, 1.0, 1.0]),
        info={"title": "Random", "licence": "CC0 1.0"},
    )


def test_scene_file_reads_back_within_each_fields_quantisation_step(tmp_path):
    scene = _random_scene(2500)
    write_scene_file(scene, tmp_path / "s.xsplat", chunk_size=1000)  # three Chunks, the last partly full

    back = read_scene_file(tmp_path / "s.xsplat")

    assert len(back) == 2500
    # Steps from FORMAT.md: half a step of each field's grid, plus float32 rounding of the ranges.
    for c in range(3):
        s = slice(c * 1000, min(2500, (c + 1) * 1000))
        extent = scene.positions[s].max(axis=0) - scene.positions[s].min(axis=0)
        assert np.all(np.abs(back.positions[s] - scene.positions[s]) <= extent / 65535 / 2 + 1e-5)
        log_range = np.log(scene.scales[s]).max() - np.log(scene.scales[s]).min()
        assert np.all(np.abs(np.log(back.scales[s]) - np.log(scene.scales[s])) <= log_range / 255 / 2 + 1e-5)
    # Three components on a 7-bit grid over +-1/sqrt2 stay within 2.5 degrees (FORMAT.md); q and -q are the same.
    dots = np.clip(np.abs(np.sum(back.rotations * scene.rotations, axis=1)), 0, 1)
    assert np.all(np.degrees(2 * np.arccos(dots)) <= 2.5)
    np.testing.assert_allclose(np.linalg.norm(back.rotations, axis=1), 1.0, atol=1e-9)
    assert np.all(np.abs(back.colours - scene.colours) <= 0.5 / 255 + 1e-9)
    assert np.all(np.abs(back.opacities - scene.opacities) <= 0.5 / 255 + 1e-9)
    np.testing.assert_allclose(back.start_position, [1, 2, 3])
    np.testing.assert_allclose(back.start_target, [-1, 0.5, 0])
    np.testing.assert_allclose(back.background, [1, 1, 1])


def _chunks(data):
    """Where a Scene file's Chunks start: after the header and its Scene info, padded to 16 bytes (FORMAT.md)."""
    return 80 + -(-int.from_bytes(data[20:24], "big") // 16) * 16


@pytest.mark.parametrize("damage, reason", [
    (lambda d: b"XSPX" + d[4:], "magic"),
    (lambda d: d[:4] + bytes.fromhex("00000002") + d[8:], "version"),
    (lambda d: d[:-1], "bytes"),
    (lambda d: d[:40], "header"),
    (lambda d: d[:8] + bytes.fromhex("00000000") + d[12:], "0 Splats"),
    (lambda d: d[:_chunks(d) + 24] + bytes.fromhex("00000001") + d[_chunks(d) + 28:], "Chunk 0 holds Splats 1"),
])
def test_damaged_scene_file_is_refused_with_its_reason(tmp_path, damage, reason):
    write_scene_file(_random_scene(10), tmp_path / "s.xsplat")
    (tmp_path / "bad.xsplat").write_bytes(damage((tmp_path / "s.xsplat").read_bytes()))

    with pytest.raises(SceneFileError, match=reason):
        read_scene_file(tmp_path / "bad.xsplat")


def test_scales_under_a_tenth_of_a_millimetre_are_stored_as_a_tenth_of_a_millimetre(tmp_path):
    # Trained scales reach e^-41 m; stored as they are, they stretch the Chunk's 8-bit log range over levels no pixel
    # shows, and the viewer's half floats flush anything under 6.1e-5 m to 0.
    scene = _random_scene(3)
    scene.scales = np.array([[1e-18, 0.05, 2e-4], [1e-4, 1e-5, 0.3], [0.01, 0.01, 0.01]])
    write_scene_file(scene, tmp_path / "s.xsplat")

    back = read_scene_file(tmp_path / "s.xsplat")

    # Within half a step of the Chunk's log range, ln(0.3) - ln(1e-4) over 255 levels: 1.6%.
    np.testing.assert_allclose(back.scales, [[1e-4, 0.05, 2e-4], [1e-4, 1e-4, 0.3], [0.01, 0.01, 0.01]], rtol=0.016)


def test_scene_info_sits_after_the_header_padded_so_the_splats_start_on_16_bytes(tmp_path):
    scene = _random_scene(3)
    scene.info = {"title": "Three Splats", "licence": "CC0 1.0"}
    write_scene_file(scene, tmp_path / "s.xsplat")
    data = (tmp_path / "s.xsplat").read_bytes()

    text = b"title: Three Splats\nlicence: CC0 1.0\n"  # 37 bytes, padded to 48
    assert int.from_bytes(data[20:24], "big") == 37
    assert data[80:117] == text
    assert data[117:128] == bytes(11)
    # One Chunk at 128, the Splats at 176: 80 + 48 + 48 + 3 x 16 bytes in all.
    assert int.from_bytes(data[128 + 28:128 + 32], "big") == 3
    assert len(data) == 80 + 48 + 48 + 3 * 16
    assert read_scene_file(tmp_path / "s.xsplat").info == {"title": "Three Splats", "licence": "CC0 1.0"}


def _dropped_layout(data):
    """The same Scene in the layout before Scene info: no length at offset 20, and the Chunks straight after the
    header."""
    return data[:20] + bytes(4) + data[24:80] + data[_chunks(data):]


@pytest.mark.parametrize("damage, reason", [
    (_dropped_layout, "no Scene info"),
    # A byte that can't start a UTF-8 sequence, in place of the title's first letter.
    (lambda d: d[:87] + b"\xff" + d[88:], "isn't UTF-8"),
    # The length claims 4000 bytes, which runs past this small file's end.
    (lambda d: d[:20] + (4000).to_bytes(4, "big") + d[24:], "runs past the file's end"),
    (lambda d: d[:20] + (4097).to_bytes(4, "big") + d[24:], "over the 4096"),
    # The newline ending the title's line made a carriage return.
    (lambda d: d[:80 + d[80:].index(b"\n")] + b"\r" + d[80 + d[80:].index(b"\n") + 1:], "carriage return"),
    # The title's line starting with a capital, so not `key: value`.
    (lambda d: d[:80] + b"T" + d[81:], "isn't `key: value`"),
    # The last byte of the text, its newline, made a space: the last line has no newline.
    (lambda d: d[:80 + int.from_bytes(d[20:24], "big") - 1] + b" " + d[80 + int.from_bytes(d[20:24], "big"):],
     "no newline"),
    # A length a byte too long takes in a padding zero.
    (lambda d: d[:20] + (int.from_bytes(d[20:24], "big") + 1).to_bytes(4, "big") + d[24:], "NUL"),
])
def test_scene_info_that_isnt_scene_info_is_refused(tmp_path, damage, reason):
    write_scene_file(_random_scene(10), tmp_path / "s.xsplat")
    (tmp_path / "bad.xsplat").write_bytes(damage((tmp_path / "s.xsplat").read_bytes()))

    with pytest.raises(SceneFileError, match=reason):
        read_scene_file(tmp_path / "bad.xsplat")


def test_scene_info_reads_back_as_given_whatever_its_characters_and_lines(tmp_path):
    scene = _random_scene(3)
    scene.info = {"title": "Zwierzyń — 森の道", "attribution": "First line\n  indented second\n\nafter a blank",
                  "a_new_key": "kept"}
    write_scene_file(scene, tmp_path / "s.xsplat")

    assert read_scene_file(tmp_path / "s.xsplat").info == scene.info


def test_scene_info_over_4096_bytes_is_refused_saying_how_big_it_is(tmp_path):
    scene = _random_scene(3)
    scene.info = {"attribution": "x" * 4090}  # "attribution: " and the newline make 4104

    with pytest.raises(SceneFileError, match="4,104 bytes, over the 4,096"):
        write_scene_file(scene, tmp_path / "s.xsplat")


def test_scene_info_that_cant_be_utf_8_is_refused_when_written(tmp_path):
    scene = _random_scene(3)
    scene.info = {"title": "half a surrogate pair \ud800"}

    with pytest.raises(SceneFileError, match="can't be written as UTF-8"):
        write_scene_file(scene, tmp_path / "s.xsplat")
