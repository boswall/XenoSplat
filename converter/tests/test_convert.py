import re
from pathlib import Path

import numpy as np
import pytest

from splatconv.camera import Camera
from splatconv.cli import main
from splatconv.convert import convert
from splatconv.ply import write_ply
from splatconv.scene import Scene
from splatconv.scene_file import read_scene_file

# Every Scene file needs a licence, or --no-licence; tests about anything else give one.
LICENCE = ["--licence", "CC0 1.0"]


def _about(axis, degrees):
    axis = np.asarray(axis, np.float64) / np.linalg.norm(axis)
    half = np.radians(degrees) / 2
    return np.concatenate([[np.cos(half)], np.sin(half) * axis])


def _long_axis(q):
    """The direction a unit quaternion (w, x, y, z) turns +X to: the first column of its rotation matrix."""
    w, x, y, z = q
    return np.array([1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y)])


def _source(path, positions, rotations=None):
    n = len(positions)
    write_ply(Scene(
        positions=np.array(positions, np.float64),
        scales=np.tile([0.2, 0.05, 0.05], (n, 1)),
        rotations=np.array(rotations if rotations is not None else [[1.0, 0, 0, 0]] * n),
        colours=np.full((n, 3), 0.5),
        opacities=np.full(n, 0.8),
    ), path)
    return path


def _splat_source(path, n, seed=1):
    """A .splat Source of n Splats on a grid a metre apart, with random shapes, colours and rotations. Returns the path
    and the values a reader should take from it: (positions, scales, rotations, colours, opacities)."""
    rng = np.random.default_rng(seed)
    positions = np.array([[i % 4, i // 4 % 4, i // 16] for i in range(n)], np.float32)
    scales = np.exp(rng.uniform(np.log(0.01), np.log(0.3), size=(n, 3))).astype(np.float32)
    rgba = rng.integers(0, 256, size=(n, 4), dtype=np.uint8)
    rgba[:, 3] = rng.integers(2, 256, size=n)  # every Splat bright enough to draw
    rotation = rng.integers(0, 256, size=(n, 4), dtype=np.uint8)
    rotation[:, 0] = 255  # never a zero rotation
    records = np.zeros(n, dtype=[("p", "<f4", 3), ("s", "<f4", 3), ("c", "u1", 4), ("r", "u1", 4)])
    records["p"], records["s"], records["c"], records["r"] = positions, scales, rgba, rotation
    path.write_bytes(records.tobytes())
    q = (rotation - 128.0) / 128.0
    return path, (positions, scales, q / np.linalg.norm(q, axis=1, keepdims=True), rgba[:, :3] / 255.0,
                  rgba[:, 3] / 255.0)


def _convert(tmp_path, source, *options):
    out = tmp_path / "out.xsplat"
    assert main(["convert", str(source), "-o", str(out), *LICENCE, *options]) == 0
    return read_scene_file(out)


def test_a_y_down_source_arrives_y_up_by_default(tmp_path):
    # Trainers write Y down. The default turn is 180° about Z, as superspl.at's viewer makes: (x, y, z) -> (-x, -y, z).
    # The Splat's long axis lies along (1, 1, 1) / √3 in the Source (+X turned about (0, -1, 1) by arccos(1/√3)), and
    # along (-1, -1, 1) / √3 once turned; a turn about X instead would put it along (1, -1, -1) / √3.
    source = _source(tmp_path / "s.ply", [[1.0, -2.0, 3.0], [0.0, 0.0, 0.0]],
                     [_about([0, -1, 1], np.degrees(np.arccos(1 / np.sqrt(3)))), [1.0, 0, 0, 0]])

    scene = _convert(tmp_path, source)

    assert len(scene) == 2
    stored = {tuple(np.round(p, 3)) for p in scene.positions}
    assert stored == {(-1.0, 2.0, 3.0), (0.0, 0.0, 0.0)}
    turned = scene.rotations[np.argmax(np.abs(scene.positions[:, 0]))]
    line = np.array([-1.0, -1.0, 1.0]) / np.sqrt(3)
    assert abs(np.dot(_long_axis(turned), line)) >= np.cos(np.radians(2.5))


@pytest.mark.parametrize("up, expected", [
    # The Source's up axis lands on +Y, turned the shortest way: -90° about X for +z, +90° about Z for +x.
    ("+z", {(1.0, 0.0, 0.0), (0.0, 0.0, -1.0), (0.0, 1.0, 0.0)}),
    ("+x", {(0.0, 1.0, 0.0), (-1.0, 0.0, 0.0), (0.0, 0.0, 1.0)}),
    ("+y", {(1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0)}),
])
def test_up_names_the_sources_axis_that_lands_on_y(tmp_path, up, expected):
    source = _source(tmp_path / "s.ply", [[1.0, 0.0, 0.0], [0.0, 1.0, 0.0], [0.0, 0.0, 1.0]])

    scene = _convert(tmp_path, source, "--up", up)

    assert {tuple(np.round(p, 3) + 0.0) for p in scene.positions} == expected


def test_rotate_turns_about_x_then_y_then_z_after_the_up_turn(tmp_path):
    # +Y turned 90° about X is +Z, and +Z turned 90° about Y is +X. Turning about Y first would leave +Y on +Z.
    source = _source(tmp_path / "s.ply", [[0.0, 1.0, 0.0]])

    scene = _convert(tmp_path, source, "--up", "+y", "--rotate", "90,90,0")

    np.testing.assert_allclose(scene.positions[0], [1.0, 0.0, 0.0], atol=1e-6)


def test_a_splat_source_reads_back_within_the_scene_files_quantisation_steps(tmp_path):
    source, (positions, scales, rotations, colours, opacities) = _splat_source(tmp_path / "s.splat", 40)

    scene = _convert(tmp_path, source, "--up", "+y")

    assert len(scene) == 40
    # The Scene file reorders Splats; each lies within a step of its own grid point, a metre from any other.
    rows = [int(np.argmin(np.linalg.norm(positions - p, axis=1))) for p in scene.positions]
    assert sorted(rows) == list(range(40))
    # Steps from FORMAT.md, one Chunk: position over the 3 m by 3 m by 2 m extent on 16 bits, log scale over its
    # range on 8 bits, rotation within 2.5 degrees, colour and opacity exactly the .splat's bytes.
    assert np.all(np.abs(scene.positions - positions[rows]) <= np.array([3, 3, 2]) / 65535 / 2 + 1e-5)
    log_range = np.log(scales).max() - np.log(scales).min()
    assert np.all(np.abs(np.log(scene.scales) - np.log(scales[rows])) <= log_range / 255 / 2 + 1e-5)
    dots = np.clip(np.abs(np.sum(scene.rotations * rotations[rows], axis=1)), 0, 1)
    assert np.all(np.degrees(2 * np.arccos(dots)) <= 2.5)
    np.testing.assert_allclose(scene.colours, colours[rows], atol=1e-9)
    np.testing.assert_allclose(scene.opacities, opacities[rows], atol=1e-9)


def test_start_camera_looks_at_the_bounds_centre_from_outside_with_every_splat_in_view(tmp_path):
    corners = [[x, y, z] for x in (0.0, 4.0) for y in (0.0, 1.0) for z in (0.0, 2.0)]
    source = _source(tmp_path / "s.ply", corners + [[1.0, 0.2, 0.5]])

    scene = _convert(tmp_path, source, "--up", "+y")

    np.testing.assert_allclose(scene.start_target, [2.0, 0.5, 1.0], atol=1e-6)
    eye = scene.start_position
    assert np.any((eye < [0.0, 0.0, 0.0]) | (eye > [4.0, 1.0, 2.0])), eye
    camera = Camera.start(scene)
    view = (scene.positions - eye) @ camera.basis().T
    assert np.all(view[:, 2] > 0)
    f = camera.focal()
    screen = np.stack([640 + f * view[:, 0] / view[:, 2], 360 - f * view[:, 1] / view[:, 2]], axis=1)
    assert np.all((screen >= 0) & (screen <= [1279, 719])), screen


def test_background_is_black_unless_given(tmp_path):
    source = _source(tmp_path / "s.ply", [[0.0, 0.0, 0.0]])

    assert tuple(_convert(tmp_path, source).background) == (0.0, 0.0, 0.0)
    assert tuple(_convert(tmp_path, source, "--background", "1,0.5,0").background) == (1.0, 128 / 255, 0.0)


def test_chunk_size_is_8192_unless_given(tmp_path):
    source = _source(tmp_path / "s.ply", [[float(i), 0.0, 0.0] for i in range(2500)])
    out = tmp_path / "out.xsplat"

    def header(*options):
        assert main(["convert", str(source), "-o", str(out), *LICENCE, *options]) == 0
        data = out.read_bytes()
        # FORMAT.md: splat_count at 8, chunk_count at 12, chunk_size at 16.
        return [int.from_bytes(data[o:o + 4], "big") for o in (8, 12, 16)]

    assert header() == [2500, 1, 8192]
    assert header("--chunk-size", "1000") == [2500, 3, 1000]


def test_a_source_missing_properties_fails_naming_them_and_writes_nothing(tmp_path, capsys):
    header = "ply\nformat binary_little_endian 1.0\nelement vertex 1\n"
    header += "".join(f"property float {n}\n" for n in ["x", "y", "z", "f_dc_0", "f_dc_1", "f_dc_2"]) + "end_header\n"
    (tmp_path / "s.ply").write_bytes(header.encode() + bytes(24))

    assert main(["convert", str(tmp_path / "s.ply"), "-o", str(tmp_path / "out.xsplat"), *LICENCE]) == 1

    error = capsys.readouterr().err
    assert ("missing properties opacity (or opacity_linear), scale_0, scale_1, scale_2, rot_0, rot_1, rot_2, rot_3"
            in error)
    assert not (tmp_path / "out.xsplat").exists()


def test_convert_refuses_an_up_axis_it_doesnt_know(tmp_path):
    source = _source(tmp_path / "s.ply", [[0.0, 0.0, 0.0]])

    with pytest.raises(ValueError, match=r"up is one of \+x, \+y, \+z, -x, -y, -z, not 'y'"):
        convert(source, tmp_path / "out.xsplat", up="y")


@pytest.mark.parametrize("option", [["--chunk-size", "0"], ["--background", "1.5,0,0"]])
def test_an_option_out_of_range_is_refused(tmp_path, option):
    source = _source(tmp_path / "s.ply", [[0.0, 0.0, 0.0]])

    with pytest.raises(SystemExit):
        main(["convert", str(source), "-o", str(tmp_path / "out.xsplat"), *LICENCE, *option])


def test_convert_reports_splats_chunks_file_size_and_psnr(tmp_path, capsys):
    source = _source(tmp_path / "s.ply", [[0.1 * i, 0.0, 0.0] for i in range(30)])
    out = tmp_path / "out.xsplat"

    assert main(["convert", str(source), "-o", str(out), *LICENCE, "--chunk-size", "8"]) == 0

    report = capsys.readouterr().out
    size = out.stat().st_size
    info = int.from_bytes(out.read_bytes()[20:24], "big")
    # FORMAT.md: header, Scene info padded to 16 bytes, 4 Chunks, 30 Splats
    assert size == 80 + -(-info // 16) * 16 + 48 * 4 + 16 * 30
    assert f"30 Splats in 4 Chunks, {size:,} bytes" in report
    assert re.search(r"PSNR (\d+\.\d|inf) dB", report), report


def test_splats_too_faint_to_draw_are_dropped_and_counted(tmp_path, capsys):
    # Opacity under 0.5/255 is stored as 0, and alpha under 1/255 is never drawn: such a Splat can't colour a pixel.
    source = tmp_path / "s.ply"
    write_ply(Scene(positions=np.array([[0.0, 0, 0], [1.0, 0, 0], [2.0, 0, 0]]), scales=np.full((3, 3), 0.1),
                    rotations=np.tile([1.0, 0, 0, 0], (3, 1)), colours=np.full((3, 3), 0.5),
                    opacities=np.array([0.8, 0.0015, 0.0025])), source)

    scene = _convert(tmp_path, source, "--up", "+y")

    np.testing.assert_allclose(sorted(scene.positions[:, 0]), [0.0, 2.0], atol=1e-6)
    assert "dropped 1 Splat too faint to draw" in capsys.readouterr().out


# The PSNR floors: each cut-down real Source in assets/test/ must keep at least this much through the Scene file's
# quantisation, measured as convert reports it, Reference renders from the Start camera before and after.
# unicorn_top.ply (ticket 10) keeps 60.2 dB as built; 12-bit positions give 59.5, 6-bit colours 55.1, and rotations
# missing their last bits 49.3. bmx_top.splat (ticket 11) keeps 67.1: its colours and opacities are bytes already and
# cost nothing, and its rotations cost the most; 12-bit positions give 60.2, 7-bit scales 62.6, 6-bit rotations 60.4.
TEST_ASSETS = Path(__file__).resolve().parents[2] / "assets" / "test"


@pytest.mark.parametrize("source, floor", [("unicorn_top.ply", 59.8), ("bmx_top.splat", 66.7)])
def test_a_real_source_keeps_the_psnr_floor_through_quantisation(tmp_path, capsys, source, floor):
    assert main(["convert", str(TEST_ASSETS / source), "-o", str(tmp_path / "out.xsplat"), *LICENCE]) == 0

    psnr = float(re.search(r"PSNR (\d+\.\d) dB", capsys.readouterr().out).group(1))
    assert psnr >= floor


SUPERSPLAT_LICENSE = """Title: BMX Bicycle
Author: Eric Cornwell (https://superspl.at/user?id=eecorn)
Source: https://superspl.at/scene/607618bb
License: CC Attribution (Creative Commons Attribution)
License URL: http://creativecommons.org/licenses/by/4.0/
Requirements: Author must be credited. Commercial use is allowed.
"""


def _convert_info(tmp_path, *options):
    source = _source(tmp_path / "bmx.ply", [[0.0, 0.0, 0.0], [1.0, 0.0, 0.0]])
    out = tmp_path / "out.xsplat"
    assert main(["convert", str(source), "-o", str(out), *options]) == 0
    return read_scene_file(out).info


def test_info_reads_superspl_ats_license_txt_into_the_scene_info(tmp_path):
    (tmp_path / "license.txt").write_text(SUPERSPLAT_LICENSE, encoding="utf-8")

    info = _convert_info(tmp_path, "--info", str(tmp_path / "license.txt"))

    assert info["title"] == "BMX Bicycle"
    assert info["author"] == "Eric Cornwell (https://superspl.at/user?id=eecorn)"
    assert info["source"] == "https://superspl.at/scene/607618bb"
    assert info["licence"] == ("CC Attribution (Creative Commons Attribution), "
                               "http://creativecommons.org/licenses/by/4.0/")
    assert "attribution" not in info


def test_each_option_sets_its_field_and_overrides_info(tmp_path):
    (tmp_path / "license.txt").write_text(SUPERSPLAT_LICENSE, encoding="utf-8")

    info = _convert_info(tmp_path, "--info", str(tmp_path / "license.txt"), "--title", "A bicycle",
                         "--author", "Someone", "--source", "https://example.org/bmx", "--licence", "CC BY 4.0",
                         "--attribution", "Bicycle by Someone,\nafter Eric Cornwell")

    assert info["title"] == "A bicycle"
    assert info["author"] == "Someone"
    assert info["source"] == "https://example.org/bmx"
    assert info["licence"] == "CC BY 4.0"
    assert info["attribution"] == "Bicycle by Someone,\nafter Eric Cornwell"


def test_options_alone_set_the_scene_info_without_a_license_txt(tmp_path):
    info = _convert_info(tmp_path, "--title", "Mine", "--licence", "CC0 1.0")

    assert info["title"] == "Mine"
    assert info["licence"] == "CC0 1.0"
    assert "author" not in info and "source" not in info


def test_the_converters_own_fields_are_always_written(tmp_path):
    from datetime import date

    from splatconv import __version__

    info = _convert_info(tmp_path, "--no-licence")

    assert info["changes"] == (f"Converted for the Xbox 360 by splatconv {__version__}: view-dependent colour removed, "
                               "quantised to 16 bytes a Splat.")
    assert info["converted"] == date.today().isoformat()
    assert info["converter"] == f"splatconv {__version__}"
    assert info["source_file"] == "bmx.ply"
    assert "licence" not in info


def test_no_licence_fails_and_writes_nothing_unless_no_licence_is_given(tmp_path, capsys):
    source = _source(tmp_path / "s.ply", [[0.0, 0.0, 0.0]])

    assert main(["convert", str(source), "-o", str(tmp_path / "out.xsplat"), "--title", "Unlicensed"]) == 1

    assert "no licence" in capsys.readouterr().err
    assert not (tmp_path / "out.xsplat").exists()


def test_scene_info_over_4_kb_fails_with_its_size_and_writes_nothing(tmp_path, capsys):
    source = _source(tmp_path / "s.ply", [[0.0, 0.0, 0.0]])

    assert main(["convert", str(source), "-o", str(tmp_path / "out.xsplat"), *LICENCE,
                 "--attribution", "x" * 4096]) == 1

    assert "over the 4,096 a Scene file holds" in capsys.readouterr().err
    assert not (tmp_path / "out.xsplat").exists()


def test_characters_outside_the_viewers_font_are_kept_as_given(tmp_path):
    info = _convert_info(tmp_path, "--title", "Zwierzyń — 森の道", "--author", "Ŝ😀", *LICENCE)

    assert info["title"] == "Zwierzyń — 森の道"
    assert info["author"] == "Ŝ😀"


def test_the_report_lists_the_scene_info_written(tmp_path, capsys):
    from splatconv import __version__

    _convert_info(tmp_path, "--title", "Listed", *LICENCE)

    report = capsys.readouterr().out
    assert "Scene info:\n  title: Listed\n  licence: CC0 1.0\n" in report
    assert f"  converter: splatconv {__version__}\n" in report
