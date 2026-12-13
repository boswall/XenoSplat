import numpy as np
import pytest

from splatconv.cli import main
from splatconv.pixels_file import read_expected_pixels
from splatconv.scene import Scene
from splatconv.scene_file import read_scene_file, write_scene_file

# Every Scene file carries Scene info.
INFO = {"title": "Render test", "licence": "CC0 1.0"}
from splatconv.testscenes import TEST_SCENES


def _render(scene_path, out_path, pixels, *options):
    """Runs splatconv render on the pixels given, (x, y) pairs; returns the colours it expects there."""
    args = ["render", str(scene_path), "-o", str(out_path), *options]
    for x, y in pixels:
        args += ["--pixel", f"{x},{y}"]
    assert main(args) == 0
    return read_expected_pixels(out_path)


@pytest.fixture
def scenes(tmp_path):
    main(["testscenes", "-o", str(tmp_path)])
    return tmp_path


# The one-Splat Test scene from its Start camera, worked by hand. The Splat sits at the origin, 2 m in front of the
# eye, so it projects to the frame's centre (640, 360): pixel centres on whole coordinates, as on the console. With a
# 60° vertical field of view the focal length is 360 / tan 30° = 623.54 px, so its 0.1 m standard deviation is
# 0.1 × 623.54 / 2 = 31.18 px: a 2D variance of 972 px², plus the 0.3 px² dilation, 972.3. As stored, its colour is
# (255, 128, 64) / 255 and its opacity 204 / 255 = 0.8, over black. A pixel d px away has alpha
# 0.8 exp(-d² / (2 × 972.3)) and colour (255, 128, 64) × alpha.
ONE_SPLAT_PIXELS = [
    ((640, 360), (204, 102, 51)),  # the centre: alpha 0.8, (204, 102.4, 51.2)
    ((671, 360), (124, 62, 31)),  # 31 px right: alpha 0.4881, (124.45, 62.47, 31.24)
    ((702, 360), (28, 14, 7)),  # 62 px right, an edge: alpha 0.1108, (28.3, 14.2, 7.1)
    ((680, 400), (39, 20, 10)),  # 40 px right and down: alpha 0.1543, (39.4, 19.8, 9.9)
    # 100 px right is 3.21 sigma, past the cutoff: background, where the Gaussian alone would give (1.2, 0.6, 0.3)
    ((740, 360), (0, 0, 0)),
    ((0, 0), (0, 0, 0)),  # the frame's corner
]


def test_one_splat_reference_render_matches_pixels_worked_by_hand(scenes, tmp_path):
    expected = _render(scenes / "one_splat.xsplat", tmp_path / "out.pixels", [xy for xy, _ in ONE_SPLAT_PIXELS])

    assert [(p.x, p.y) for p in expected.pixels] == [xy for xy, _ in ONE_SPLAT_PIXELS]
    assert [p.rgb for p in expected.pixels] == [rgb for _, rgb in ONE_SPLAT_PIXELS]
    # The Start camera, unless another is given.
    camera = expected.camera
    np.testing.assert_allclose(camera.eye, [0, 0, 2])
    np.testing.assert_allclose(camera.target, [0, 0, 0])
    assert (camera.width, camera.height, camera.fov_y, expected.tolerance) == (1280, 720, 60.0, 4)


def test_splats_blend_back_to_front_whatever_their_order_in_the_file(tmp_path):
    # Blue (opacity 0.5, stored 128 / 255) 1 m in front of red (0.8), both on the camera's axis, the front one first in
    # the file. At the centre pixel each Splat's alpha is its opacity. Back to front over black: red gives
    # (0.8, 0, 0); blue then gives R = 0.8 × 127/255 × 255 = 101.6 and B = 128. Front to back would give (204, 0, 26).
    scene = Scene(
        info=INFO,
        positions=np.array([[0.0, 0.0, 1.0], [0.0, 0.0, 0.0]]),
        scales=np.full((2, 3), 0.1),
        rotations=np.array([[1.0, 0, 0, 0], [1.0, 0, 0, 0]]),
        colours=np.array([[0.0, 0.0, 1.0], [1.0, 0.0, 0.0]]),
        opacities=np.array([0.5, 0.8]),
        start_position=np.array([0.0, 0.0, 3.0]),
        start_target=np.array([0.0, 0.0, 0.0]),
    )
    write_scene_file(scene, tmp_path / "two.xsplat")

    expected = _render(tmp_path / "two.xsplat", tmp_path / "two.pixels", [(640, 360)])

    assert expected.pixels[0].rgb == (102, 0, 128)


def test_a_rotated_splat_is_stretched_along_its_turned_axis(tmp_path):
    # Scale (0.2, 0.05, 0.05) turned 90° about Z, so its long axis lies along Y; 2 m away, f / d = 311.77 px/m. Its 2D
    # variances are (0.05 × 311.77)² + 0.3 = 243.3 px² across and (0.2 × 311.77)² + 0.3 = 3888.3 px² up the screen.
    # Colour (255, 128, 64) / 255 and opacity 0.8, as in the one-Splat Test scene.
    s = np.sqrt(0.5)
    scene = Scene(
        info=INFO,
        positions=np.zeros((1, 3)), scales=np.array([[0.2, 0.05, 0.05]]), rotations=np.array([[s, 0, 0, s]]),
        colours=np.array([[1.0, 0.5, 0.25]]), opacities=np.array([0.8]),
        start_position=np.array([0.0, 0.0, 2.0]), start_target=np.zeros(3),
    )
    write_scene_file(scene, tmp_path / "long.xsplat")
    pixels = [
        ((640, 298), (124, 62, 31)),  # 62 px up: alpha 0.8 exp(-62² / (2 × 3888.3)) = 0.4880
        ((671, 360), (28, 14, 7)),  # 31 px right: alpha 0.8 exp(-31² / (2 × 243.3)) = 0.1110
        ((702, 360), (0, 0, 0)),  # 62 px right: alpha 0.0003, under 1/255
    ]
    expected = _render(tmp_path / "long.xsplat", tmp_path / "long.pixels", [xy for xy, _ in pixels])

    assert [p.rgb for p in expected.pixels] == [rgb for _, rgb in pixels]


def test_render_takes_a_camera_other_than_the_start_camera(scenes, tmp_path):
    # From (0.5, 0.25, 2) looking straight down -Z, the Splat at the origin is 0.5 m left and 0.25 m below the axis:
    # x = 640 - 311.77 × 0.5 = 484.1, y = 360 + 311.77 × 0.25 = 437.9 (screen y grows down).
    expected = _render(scenes / "one_splat.xsplat", tmp_path / "moved.pixels", [(484, 438), (640, 360)],
                       "--eye", "0.5,0.25,2", "--target", "0.5,0.25,0")

    assert [p.rgb for p in expected.pixels] == [(204, 102, 51), (0, 0, 0)]
    np.testing.assert_allclose(expected.camera.eye, [0.5, 0.25, 2])
    np.testing.assert_allclose(expected.camera.target, [0.5, 0.25, 0])


def _one_splat_at(position, tmp_path):
    """The one-Splat Test scene's Splat (scale 0.1, colour (255, 128, 64) / 255, opacity 0.8) at position, its Start
    camera 2 m along +Z looking down -Z."""
    scene = Scene(
        info=INFO,
        positions=np.array([position]), scales=np.full((1, 3), 0.1), rotations=np.array([[1.0, 0, 0, 0]]),
        colours=np.array([[1.0, 0.5, 0.25]]), opacities=np.array([0.8]),
        start_position=np.array([0.0, 0.0, 2.0]), start_target=np.zeros(3),
    )
    write_scene_file(scene, tmp_path / "placed.xsplat")
    return tmp_path / "placed.xsplat"


def test_a_splat_centred_outside_the_widened_frustum_isnt_drawn_however_far_it_reaches(tmp_path):
    # 2 cm in front of the eye and 0.5 m to the right: x/d = 25, past 1.3 × 640 / 623.54 = 1.334. Its centre would
    # project 15,588 px right of the frame's centre, but so close the Jacobian's -f x / d² term makes it 78,000 px
    # wide (σ² = 0.01 × ((f/d)² + (f x / d²)²) = 6.08e9 px²): the frame's centre is 0.2σ in, alpha 0.784, and without
    # the cull it would be (200, 100, 50). A camera sweeping past such a Splat would flash the whole frame.
    expected = _render(_one_splat_at([0.5, 0.0, 1.98], tmp_path), tmp_path / "out.pixels", [(640, 360)])

    assert expected.pixels[0].rgb == (0, 0, 0)


def test_a_splat_centred_just_off_the_frames_edge_still_reaches_into_it(tmp_path):
    # 2 m away with x/d = 1.1 × 640 / 623.54 = 1.12904, inside the 1.3× margin: its centre is at x = 640 + 704.0 =
    # 1344, 64 px past the right edge. Across, σ² = 0.01 × (f/d)² × (1 + 1.12904²) + 0.3 = 2211.3 px², σ = 47.02 px;
    # pixel 1279 is 65.0 px left of it, alpha 0.8 exp(-65.0² / (2 × 2211.3)) = 0.30775: (78.48, 39.39, 19.69).
    x = 2.0 * 1.1 * 640 / (360 / np.tan(np.radians(30)))
    expected = _render(_one_splat_at([x, 0.0, 0.0], tmp_path), tmp_path / "out.pixels", [(1279, 360)])

    assert expected.pixels[0].rgb == (78, 39, 20)


def test_one_splat_expected_pixels_file_is_big_endian_at_the_format_specs_offsets(scenes):
    data = (scenes / "one_splat.pixels").read_bytes()

    # Expected bytes worked out by hand from FORMAT.md, "Expected-pixels file".
    assert data[0:4] == b"XPIX"
    assert data[4:8] == bytes.fromhex("00000001")  # version
    assert data[8:16] == bytes.fromhex("00000500 000002d0")  # 1280 x 720
    assert data[16:28] == bytes.fromhex("00000000 00000000 40000000")  # eye (0, 0, 2.0f): the Start camera
    assert data[28:40] == bytes(12)  # target (0, 0, 0)
    assert data[40:52] == bytes.fromhex("42700000 3c23d70a 447a0000")  # fov_y 60.0f, near 0.01f, far 1000.0f
    assert data[52:56] == bytes.fromhex("00000004")  # tolerance
    count = int.from_bytes(data[56:60], "big")
    assert data[60:64] == bytes(4)
    assert len(data) == 64 + 8 * count
    pixels = {}
    for i in range(count):
        record = data[64 + 8 * i:72 + 8 * i]
        assert record[7] == 0
        pixels[(int.from_bytes(record[0:2], "big"), int.from_bytes(record[2:4], "big"))] = tuple(record[4:7])

    # The centre, an edge (62 px out along an axis, as worked in ONE_SPLAT_PIXELS) and the background.
    assert pixels[(640, 360)] == (204, 102, 51)
    edges = [(702, 360), (578, 360), (640, 422), (640, 298)]
    assert any(pixels.get(xy) == (28, 14, 7) for xy in edges), pixels
    beyond_cutoff = [xy for xy in pixels if np.hypot(xy[0] - 640, xy[1] - 360) > 3 * 31.2 * np.sqrt(2)]
    assert beyond_cutoff and all(pixels[xy] == (0, 0, 0) for xy in beyond_cutoff), pixels


def test_every_test_scene_checks_some_background_and_some_splat(scenes):
    for name in TEST_SCENES:
        # A Scene file stores its background as 8-bit colours, so scaling back is exact.
        background = tuple(int(round(c * 255)) for c in read_scene_file(scenes / f"{name}.xsplat").background)
        colours = [p.rgb for p in read_expected_pixels(scenes / f"{name}.pixels").pixels]

        assert background in colours, name
        assert any(c != background for c in colours), name
