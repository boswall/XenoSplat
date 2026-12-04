"""The converter's command line: splatconv <command> ..."""

import argparse
import sys

from splatconv.render import FAR, FOV_Y, NEAR, Camera, reference_pixels, write_expected_pixels
from splatconv.scene_file import SceneFileError, read_scene_file
from splatconv.testscenes import write_test_scenes


def _floats(n: int):
    def parse(text: str) -> list[float]:
        values = [float(v) for v in text.split(",")]
        if len(values) != n:
            raise argparse.ArgumentTypeError(f"expected {n} comma-separated numbers, got {text!r}")
        return values
    return parse


def _pixel(text: str) -> tuple[int, int]:
    try:
        x, y = (int(v) for v in text.split(","))
    except ValueError:
        raise argparse.ArgumentTypeError(f"expected x,y, got {text!r}") from None
    return x, y


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(prog="splatconv", description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)

    testscenes = commands.add_parser("testscenes", help="write every Test scene as .ply, .xsplat and .pixels")
    testscenes.add_argument("-o", "--out", required=True, help="folder to write them into")

    render = commands.add_parser("render", help="write a Scene file's Reference render as an expected-pixels file")
    render.add_argument("scene", help="the Scene file (.xsplat)")
    render.add_argument("-o", "--out", required=True, help="the expected-pixels file to write (.pixels)")
    render.add_argument("--eye", type=_floats(3), help="x,y,z of the camera (default: the Start camera's)")
    render.add_argument("--target", type=_floats(3), help="x,y,z it looks at (default: the Start camera's)")
    render.add_argument("--fov", type=float, default=FOV_Y, help="vertical field of view, degrees")
    render.add_argument("--near", type=float, default=NEAR, help="near plane, metres")
    render.add_argument("--far", type=float, default=FAR, help="far plane, metres")
    render.add_argument("--pixel", type=_pixel, action="append",
                        help="x,y of a pixel to check; repeat for more (default: chosen from the render)")

    args = parser.parse_args(argv)
    if args.command == "testscenes":
        for path in write_test_scenes(args.out):
            print(path)
    elif args.command == "render":
        try:
            scene = read_scene_file(args.scene)
            camera = Camera(eye=args.eye if args.eye is not None else scene.start_position,
                            target=args.target if args.target is not None else scene.start_target,
                            fov_y=args.fov, near=args.near, far=args.far)
            write_expected_pixels(reference_pixels(scene, camera, args.pixel), args.out)
        except (SceneFileError, ValueError, OSError) as e:
            print(f"splatconv: {e}", file=sys.stderr)
            return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
