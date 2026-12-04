"""The converter's command line: splatconv <command> ..."""

import argparse
import sys

from splatconv.testscenes import write_test_scenes


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(prog="splatconv", description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)

    testscenes = commands.add_parser("testscenes", help="write every Test scene as .ply and .xsplat")
    testscenes.add_argument("-o", "--out", required=True, help="folder to write them into")

    args = parser.parse_args(argv)
    if args.command == "testscenes":
        for path in write_test_scenes(args.out):
            print(path)
    return 0


if __name__ == "__main__":
    sys.exit(main())
