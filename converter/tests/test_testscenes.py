import numpy as np
import pytest

from splatconv import __version__
from splatconv.cli import main
from splatconv.pixels_file import read_expected_pixels
from splatconv.render import TOLERANCE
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
    info = (b"title: Test scene one_splat\n"
            b"licence: CC0 1.0\n"
            b"changes: Converted for the Xbox 360 by splatconv " + __version__.encode() +
            b": view-dependent colour removed, quantised to 16 bytes a Splat.\n"
            b"converted: 2026-12-13\n"
            b"converter: splatconv " + __version__.encode() + b"\n"
            b"source_file: one_splat.ply\n")
    chunks = 80 + -(-len(info) // 16) * 16
    assert len(data) == chunks + 48 + 16
    assert data[0:4] == b"XSPL"
    assert data[4:8] == bytes.fromhex("00000001")  # version
    assert data[8:12] == bytes.fromhex("00000001")  # splat_count
    assert data[12:16] == bytes.fromhex("00000001")  # chunk_count
    assert data[16:20] == bytes.fromhex("00002000")  # chunk_size 8192
    assert data[20:24] == len(info).to_bytes(4, "big")  # info_bytes
    assert data[24:36] == bytes.fromhex("00000000 00000000 40000000")  # start_position (0, 0, 2.0f)
    assert data[48:52] == bytes.fromhex("00000000")  # black background
    assert data[80:80 + len(info)] == info
    assert data[80 + len(info):chunks] == bytes(chunks - 80 - len(info))
    # Chunk 0
    assert data[chunks + 24:chunks + 32] == bytes.fromhex("00000000 00000001")  # first_splat, splat_count
    assert data[chunks + 32:chunks + 36] == bytes.fromhex("c0135d8e")  # log_scale_min = ln(0.1) as f32
    # Splat 0, on 16 bytes
    splat = data[chunks + 48:chunks + 64]
    assert (chunks + 48) % 16 == 0
    assert splat[0:9] == bytes(9)  # position and scale at the bottom of empty ranges
    assert splat[9:12] == bytes.fromhex("102040")  # identity: largest is w, the others 0 -> q = 64
    assert splat[12:16] == bytes([255, 128, 64, 204])  # colour (1, 0.5, 0.25), opacity 0.8


def test_every_test_scene_but_many_is_cc0_and_each_is_named_with_a_fixed_conversion_date(tmp_path):
    main(["testscenes", "-o", str(tmp_path)])

    for path in sorted(tmp_path.glob("*.xsplat")):
        if path.stem.startswith("broken_"):
            continue
        info = read_scene_file(path).info
        assert info["title"] == f"Test scene {path.stem}"
        assert info.get("licence") == (None if path.stem == "many" else "CC0 1.0")
        assert info["converted"] == "2026-12-13"
        assert info["source_file"] == f"{path.stem}.ply"


def test_many_is_written_with_no_licence(tmp_path):
    main(["testscenes", "-o", str(tmp_path)])

    assert "licence" not in read_scene_file(tmp_path / "many.xsplat").info
    assert b"\nlicence: " not in (tmp_path / "many.xsplat").read_bytes()


# xsdk's 10x20 font (xsdk src/text_font.h) has no CJK and no emoji.
OUTSIDE_THE_FONT = ("\u6771", "\U0001F984")


def test_overlap_has_a_long_attribution_with_characters_outside_the_font(tmp_path):
    main(["testscenes", "-o", str(tmp_path)])

    attribution = read_scene_file(tmp_path / "overlap.xsplat").info["attribution"]

    # Longer than three rows of the Viewer's info page, 57 cells each, and over more than one line of its own.
    assert len(attribution) > 3 * 57
    assert "\n" in attribution
    assert all(character in attribution for character in OUTSIDE_THE_FONT)


def test_test_scenes_are_the_same_bytes_every_run(tmp_path):
    main(["testscenes", "-o", str(tmp_path / "a")])
    main(["testscenes", "-o", str(tmp_path / "b")])

    names = sorted(p.name for p in (tmp_path / "a").iterdir())
    assert names == sorted(p.name for p in (tmp_path / "b").iterdir())
    for scene in ("one_splat", "grid", "stretched"):
        for suffix in (".ply", ".xsplat", ".pixels"):
            assert scene + suffix in names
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


def test_broken_layout_is_the_good_scene_in_the_layout_before_scene_info(tmp_path):
    good, broken, path = _broken(tmp_path, "broken_layout")
    chunks = 80 + -(-int.from_bytes(good[20:24], "big") // 16) * 16

    assert broken == good[:20] + bytes(4) + good[24:80] + good[chunks:]
    with pytest.raises(SceneFileError, match="no Scene info"):
        read_scene_file(path)


def test_broken_info_claims_more_scene_info_than_the_file_holds(tmp_path):
    good, broken, path = _broken(tmp_path, "broken_info")

    assert len(broken) == len(good) and broken[:20] == good[:20] and broken[24:] == good[24:]
    assert broken[20:24] == (4000).to_bytes(4, "big")
    with pytest.raises(SceneFileError, match="Scene info of 4000 bytes runs past the file's end"):
        read_scene_file(path)


# The grid Test scene from its Start camera, worked by hand: 7 columns at x = -1.8 to 1.8 m and 4 rows at y = -0.9 to
# 0.9 m, every 0.6 m, on the plane z = 0, seen from 2 m along +Z. The focal length is 360 / tan 30° = 623.54 px, so a
# point (x, y, 0) lands at (640 + 311.77 x, 360 - 311.77 y). Each Splat is round, 0.05 m across each axis (15.6 px),
# with opacity 0.9 over black, so its centre pixel, under half a pixel from the centre, holds 0.9 of its colour.
PIXELS_PER_METRE_AT_2M = 360 / np.tan(np.radians(30)) / 2


def _screen(scene, i):
    """By hand: where Splat i's centre lands, for a Splat on the plane z = 0 seen from 2 m along +Z."""
    return np.array([640 + PIXELS_PER_METRE_AT_2M * scene.positions[i, 0],
                     360 - PIXELS_PER_METRE_AT_2M * scene.positions[i, 1]])


def _angle_about_z(scene, i):
    """Splat i's turn about Z, radians, for a rotation about Z alone."""
    return 2 * np.arctan2(scene.rotations[i, 3], scene.rotations[i, 0])


def test_grid_test_scene_puts_each_splat_where_the_projection_says(tmp_path):
    main(["testscenes", "-o", str(tmp_path)])
    scene = read_scene_file(tmp_path / "grid.xsplat")
    expected = {(p.x, p.y): p.rgb for p in read_expected_pixels(tmp_path / "grid.pixels").pixels}

    assert len(scene) == 28
    for row in range(4):
        for column in range(7):
            x, y = -1.8 + 0.6 * column, -0.9 + 0.6 * row
            pixel = (round(640 + PIXELS_PER_METRE_AT_2M * x), round(360 - PIXELS_PER_METRE_AT_2M * y))
            colour = scene.colours[7 * row + column]
            assert pixel in expected, (row, column)
            np.testing.assert_allclose(expected[pixel], 0.9 * 255 * colour, atol=2, err_msg=str((row, column)))
    # The colours differ from each other, so that a Splat drawn in another's place fails.
    assert len({tuple(c) for c in np.round(scene.colours * 255)}) == 28


def _flat_splat_colour(scene, i, pixel):
    """By hand: the colour Splat i alone gives pixel (x, y) over black, for a Splat lying flat in the plane z = 0 and
    turned only about Z, seen from 2 m along +Z. Its depth adds next to nothing to the ellipse there (under 0.02 px²),
    so the 2D covariance is the scales times PIXELS_PER_METRE_AT_2M, turned by the Splat's angle (screen y grows
    down), plus 0.3 px² across both axes. Uses the values as stored."""
    angle = _angle_about_z(scene, i)
    centre = _screen(scene, i)
    major = np.array([np.cos(angle), -np.sin(angle)])
    minor = np.array([np.sin(angle), np.cos(angle)])
    sigmas = np.sqrt((PIXELS_PER_METRE_AT_2M * scene.scales[i, :2]) ** 2 + 0.3)
    offset = np.asarray(pixel, float) - centre
    a, b = offset @ major / sigmas[0], offset @ minor / sigmas[1]
    if abs(a) > 3 or abs(b) > 3:
        return np.zeros(3)
    return 255 * scene.colours[i] * scene.opacities[i] * np.exp(-(a * a + b * b) / 2)


def test_stretched_test_scene_draws_each_flat_splat_along_its_angle(tmp_path):
    main(["testscenes", "-o", str(tmp_path)])
    scene = read_scene_file(tmp_path / "stretched.xsplat")
    pixels = read_expected_pixels(tmp_path / "stretched.pixels").pixels

    # Flat Splats turned only about Z, the rest tilted out of the plane.
    flat = [i for i in range(len(scene))
            if abs(scene.rotations[i, 1]) < 1e-9 and abs(scene.rotations[i, 2]) < 1e-9 and scene.scales[i, 2] < 0.001]
    assert len(flat) >= 5 and len(scene) - len(flat) >= 3
    angles = {round(float(np.degrees(_angle_about_z(scene, i)))) % 180 for i in flat}
    assert len(angles) >= 5, angles
    checked = 0
    for p in pixels:
        near = [i for i in flat if np.any(_flat_splat_colour(scene, i, (p.x, p.y)))]
        if len(near) == 1:
            np.testing.assert_allclose(p.rgb, _flat_splat_colour(scene, near[0], (p.x, p.y)), atol=2,
                                       err_msg=str((p.x, p.y)))
            checked += 1
    assert checked >= 3 * len(flat)


def test_stretched_test_scene_has_a_splat_only_the_dilation_makes_visible_off_its_centre(tmp_path):
    main(["testscenes", "-o", str(tmp_path)])
    scene = read_scene_file(tmp_path / "stretched.xsplat")
    pixels = read_expected_pixels(tmp_path / "stretched.pixels").pixels

    # Undilated, a minor axis under 0.17 px reaches its 3 sigma cutoff within half a pixel of the centre, so a pixel
    # further out along it would keep the background. Dilated, its sigma is about 0.57 px, and such a pixel takes
    # colour.
    thin = [i for i in range(len(scene)) if PIXELS_PER_METRE_AT_2M * scene.scales[i, 1] < 0.17]
    assert len(thin) == 1
    i = thin[0]
    centre = _screen(scene, i)
    angle = _angle_about_z(scene, i)
    minor = np.array([np.sin(angle), np.cos(angle)])
    undilated_reach = 3 * PIXELS_PER_METRE_AT_2M * scene.scales[i, 1]
    across = [p for p in pixels if abs((np.array([p.x, p.y]) - centre) @ minor) > undilated_reach + 0.1]
    lit = [p for p in across if np.linalg.norm(np.array([p.x, p.y]) - centre) < 2 and max(p.rgb) > 3 * TOLERANCE]
    assert lit, across


# Past one piece of an instanced draw: 65,535 vertices hold 10,922 quads of 6.
INSTANCES_PER_PIECE = 65535 // 6


def test_many_test_scene_needs_more_than_one_piece_and_checks_splats_from_the_second(tmp_path):
    main(["testscenes", "-o", str(tmp_path)])
    scene = read_scene_file(tmp_path / "many.xsplat")
    pixels = read_expected_pixels(tmp_path / "many.pixels").pixels

    assert len(scene) > INSTANCES_PER_PIECE and len(scene) >= 10_000
    header = np.frombuffer((tmp_path / "many.xsplat").read_bytes(), HEADER, count=1)[0]
    assert header["chunk_count"] > 1
    assert np.all(scene.positions[:, 2] == 0)  # one depth, so file order is draw order until the sort
    # Each Splat's centre pixel, where the hand-worked projection puts it, holds its colour at opacity 0.9 times the
    # Gaussian over the pixel's offset from the centre, the round sigma dilated: the Splats are far enough apart that
    # their neighbours add next to nothing there.
    centres = {tuple(np.round(_screen(scene, i)).astype(int)): i for i in range(len(scene))}
    checked = [(p, centres[(p.x, p.y)]) for p in pixels if (p.x, p.y) in centres]
    for p, i in checked:
        variance = (PIXELS_PER_METRE_AT_2M * scene.scales[i, 0]) ** 2 + 0.3
        offset = np.array([p.x, p.y]) - _screen(scene, i)
        alpha = 0.9 * np.exp(-(offset @ offset) / (2 * variance))
        np.testing.assert_allclose(p.rgb, alpha * 255 * scene.colours[i], atol=2, err_msg=str((p.x, p.y, i)))
    assert len(checked) >= 20
    assert any(i >= INSTANCES_PER_PIECE for _, i in checked)


def test_overlap_test_scene_blends_each_stack_back_to_front_whatever_its_file_order(tmp_path):
    main(["testscenes", "-o", str(tmp_path)])
    scene = read_scene_file(tmp_path / "overlap.xsplat")
    expected = {(p.x, p.y): p.rgb for p in read_expected_pixels(tmp_path / "overlap.pixels").pixels}

    # Six stacks of three round Splats, each stack on one line of sight from the Start camera at (0, 0, 2), through
    # (x, y, 0) on the plane z = 0: front red 1.4 m deep, middle green 2.0 m, back blue 2.6 m, all opacity 0.6. At a
    # stack's centre pixel each Splat's alpha is its opacity, so back to front over black: blue gives B = 0.6; green
    # G = 0.6 and B = 0.24; red R = 0.6, G = 0.24, B = 0.096: (153, 61.2, 24.5). Front to back would end blue on top,
    # (24.5, 61.2, 153).
    assert len(scene) == 18
    stacks = [(x, y) for y in (0.45, -0.45) for x in (-1.2, 0.0, 1.2)]
    depth = 2.0 - scene.positions[:, 2]
    orders = set()
    for k, (x, y) in enumerate(stacks):
        pixel = (round(640 + PIXELS_PER_METRE_AT_2M * x), round(360 - PIXELS_PER_METRE_AT_2M * y))
        assert pixel in expected, k
        np.testing.assert_allclose(expected[pixel], (153, 61, 24), atol=1, err_msg=str(k))
        # The stack's Splats in the file's order, by depth rank: 0 the front.
        stack = np.arange(3 * k, 3 * k + 3)
        np.testing.assert_allclose(sorted(depth[stack]), [1.4, 2.0, 2.6], atol=1e-3)
        orders.add(tuple(np.argsort(np.argsort(depth[stack]))))
    # Every file order of three appears, so a draw in any order but back to front gets some stack wrong.
    assert len(orders) == 6


def test_surround_test_scene_has_chunks_wholly_behind_its_start_camera_and_draws_those_in_front(tmp_path):
    main(["testscenes", "-o", str(tmp_path)])
    data = (tmp_path / "surround.xsplat").read_bytes()
    header = np.frombuffer(data, HEADER, count=1)[0]
    # After the header and its Scene info, padded to 16 bytes (FORMAT.md).
    offset = HEADER.itemsize + -(-int(header["info_bytes"]) // 16) * 16
    chunks = np.frombuffer(data, CHUNK, count=int(header["chunk_count"]), offset=offset)
    eye = header["start_position"].astype(np.float64)
    forward = header["start_target"].astype(np.float64) - eye
    forward /= np.linalg.norm(forward)

    def depths(chunk):
        corners = np.array([[(chunk["box_min"], chunk["box_max"])[(k >> axis) & 1][axis] for axis in range(3)]
                            for k in range(8)], np.float64)
        return (corners - eye) @ forward

    behind = [c for c, chunk in enumerate(chunks) if depths(chunk).max() < 0.0]
    in_front = [c for c, chunk in enumerate(chunks) if depths(chunk).min() > 0.0]
    # A ring of 8 sectors, ahead along -Z: the 4 whose boxes lie past 90 degrees either side are wholly behind.
    assert len(behind) == 4 and len(in_front) == 4
    expected = read_expected_pixels(tmp_path / "surround.pixels")
    background = tuple(int(round(c * 255)) for c in read_scene_file(tmp_path / "surround.xsplat").background)
    assert sum(pixel.rgb != background for pixel in expected.pixels) >= 8


def test_faint_test_scene_checks_pixels_a_quad_short_of_its_splats_reach_would_lose(tmp_path):
    main(["testscenes", "-o", str(tmp_path)])
    scene = read_scene_file(tmp_path / "faint.xsplat")
    expected = read_expected_pixels(tmp_path / "faint.pixels")
    camera = expected.camera
    view = (scene.positions - np.asarray(camera.eye)) @ camera.basis().T
    centres = np.stack([camera.width / 2 + camera.focal() * view[:, 0] / view[:, 2],
                        camera.height / 2 - camera.focal() * view[:, 1] / view[:, 2]], axis=1)
    sigmas = scene.scales[:, 0] * camera.focal() / view[:, 2]
    # Where alpha falls to 1/255 (FORMAT.md, "Extent"), in standard deviations.
    reaches = np.minimum(3.0, np.sqrt(2.0 * np.log(np.maximum(255.0 * scene.opacities, 1.0))))

    past_half = set()
    for pixel in expected.pixels:
        d = np.hypot(*(np.array([pixel.x, pixel.y]) - centres).T) / sigmas
        s = int(np.argmin(d))
        if reaches[s] < 3.0 and reaches[s] / 2 < d[s] < reaches[s] and max(pixel.rgb) > 2 * expected.tolerance:
            past_half.add(s)
    assert len(past_half) >= 3
