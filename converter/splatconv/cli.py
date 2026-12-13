"""The converter's command line: splatconv <command> ..."""

import argparse
import sys

from splatconv.camera import FAR, NEAR, Camera
from splatconv.convert import DEFAULT_UP, UP_TURNS, convert, read_license_txt
from splatconv.pixels_file import write_expected_pixels
from splatconv.ply import SourceError
from splatconv.render import reference_pixels
from splatconv.scene_file import DEFAULT_CHUNK_SIZE, SceneFileError, read_scene_file
from splatconv.testscenes import write_test_scenes


def _floats(n: int):
    def parse(text: str) -> list[float]:
        values = [float(v) for v in text.split(",")]
        if len(values) != n:
            raise argparse.ArgumentTypeError(f"expected {n} comma-separated numbers, got {text!r}")
        return values
    return parse


def _colour(text: str) -> list[float]:
    values = _floats(3)(text)
    if not all(0.0 <= v <= 1.0 for v in values):
        raise argparse.ArgumentTypeError(f"each of R, G and B lies between 0 and 1, got {text!r}")
    return values


def _positive(text: str) -> int:
    try:
        value = int(text)
    except ValueError:
        value = 0
    if value < 1:
        raise argparse.ArgumentTypeError(f"expected a whole number above 0, got {text!r}")
    return value


def _pixel(text: str) -> tuple[int, int]:
    try:
        x, y = (int(v) for v in text.split(","))
    except ValueError:
        raise argparse.ArgumentTypeError(f"expected x,y, got {text!r}") from None
    return x, y


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(prog="splatconv", description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)

    convert_command = commands.add_parser("convert",
                                          help="convert a Source (.ply or .splat) into a Scene file (.xsplat)")
    convert_command.add_argument("source", help="the Source: a trainer's .ply, or an antimatter15 .splat")
    convert_command.add_argument("-o", "--out", required=True, help="the Scene file to write (.xsplat)")
    convert_command.add_argument("--up", choices=sorted(UP_TURNS), default=DEFAULT_UP,
                      help=f"the Source's axis that points up (default {DEFAULT_UP}, as trainers and .splat files "
                           "write)")
    convert_command.add_argument("--rotate", type=_floats(3), default=[0.0, 0.0, 0.0], metavar="X,Y,Z",
                      help="then turn it this many degrees about X, then Y, then Z")
    convert_command.add_argument("--background", type=_colour, default=[0.0, 0.0, 0.0], metavar="R,G,B",
                      help="the colour behind the Scene, each 0 to 1 in display space (default black)")
    convert_command.add_argument("--chunk-size", type=_positive, default=DEFAULT_CHUNK_SIZE,
                      help=f"Splats in each Chunk (default {DEFAULT_CHUNK_SIZE})")
    convert_command.add_argument("--info", metavar="LICENSE_TXT",
                      help="superspl.at's license.txt, for the Scene info's title, author, source and licence")
    for name, what in (("title", "the Scene's title"), ("author", "who made the Source"),
                       ("source", "where the Source came from, such as its page"),
                       ("licence", "the licence the Scene is under"),
                       ("attribution", "the credit the licence asks for; may run over several lines")):
        convert_command.add_argument(f"--{name}", dest=f"info_{name}", help=f"{what}, over any --info gives")
    convert_command.add_argument("--no-licence", action="store_true",
                      help="write the Scene file even with no licence from --info or --licence")

    testscenes = commands.add_parser("testscenes", help="write every Test scene as .ply, .xsplat and .pixels")
    testscenes.add_argument("-o", "--out", required=True, help="folder to write them into")

    render = commands.add_parser("render", help="write a Scene file's Reference render as an expected-pixels file")
    render.add_argument("scene", help="the Scene file (.xsplat)")
    render.add_argument("-o", "--out", required=True, help="the expected-pixels file to write (.pixels)")
    render.add_argument("--eye", type=_floats(3), help="x,y,z of the camera (default: the Start camera's)")
    render.add_argument("--target", type=_floats(3), help="x,y,z it looks at (default: the Start camera's)")
    render.add_argument("--near", type=float, default=NEAR, help="near plane, metres")
    render.add_argument("--far", type=float, default=FAR, help="far plane, metres")
    render.add_argument("--pixel", type=_pixel, action="append",
                        help="x,y of a pixel to check; repeat for more (default: chosen from the render)")

    args = parser.parse_args(argv)
    if args.command == "convert":
        try:
            info = read_license_txt(args.info) if args.info else {}
            for key in ("title", "author", "source", "licence", "attribution"):
                if getattr(args, f"info_{key}") is not None:
                    info[key] = getattr(args, f"info_{key}")
            print(convert(args.source, args.out, up=args.up, rotate=args.rotate, background=args.background,
                          chunk_size=args.chunk_size, info=info, no_licence=args.no_licence))
        except (SourceError, ValueError, OSError) as e:
            print(f"splatconv: {e}", file=sys.stderr)
            return 1
    elif args.command == "testscenes":
        for path in write_test_scenes(args.out):
            print(path)
    elif args.command == "render":
        try:
            scene = read_scene_file(args.scene)
            camera = Camera.start(scene, eye=args.eye, target=args.target, near=args.near, far=args.far)
            write_expected_pixels(reference_pixels(scene, camera, args.pixel), args.out)
        except (SceneFileError, ValueError, OSError) as e:
            print(f"splatconv: {e}", file=sys.stderr)
            return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
