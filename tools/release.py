#!/usr/bin/env python3
"""Builds XenoSplat's release archive, dist/XenoSplat-<version>.7z, and checks it.

It builds both titles, converts the five bundled Scenes from their Sources in assets/sources/ (kept out of git, each
with superspl.at's license.txt), and writes the installed layout under one XenoSplat folder: default.xex, scenes/
with the bundled Scenes, tests/ with the Check title and the files its screens run needs, a README, and the licences:
LICENSE.txt, XenoSplat's own, and THIRD_PARTY_NOTICES.txt, xsdk's licence and the notices xsdk asks every title to
ship. Then it checks the archive: every expected file present, every bundled Scene file read back by the converter's
reader with a licence in its Scene info, and the licence files holding the notices they must. An archive that fails
its check is deleted.

    python3 tools/release.py                   # build, convert, write and check the archive
    python3 tools/release.py --check ARCHIVE   # check an archive already written (a .7z, or an older .zip)

7-Zip's 7z (Fedora's 7zip package) writes the archive and unpacks it for the check. The converter runs from converter/ with this Python, which needs numpy. xsdk is found at
../xsdk beside the repo, or XSDK_DIR; its toolchain at ~/xsdk-gcc, or XSDK_TOOLCHAIN.
"""

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from typing import NamedTuple

REPO = Path(__file__).resolve().parent.parent
# The converter's reader, for the credits and the archive's check.
sys.path.insert(0, str(REPO / "converter"))
from splatconv.scene_file import SceneFileError, read_scene_file  # noqa: E402

TEMPLATES = REPO / "tools" / "release"
SOURCES = REPO / "assets" / "sources"
TEST = REPO / "assets" / "test"
DIST = REPO / "dist"
# The one folder the archive holds, which a console owner copies onto the console.
RELEASE_FOLDER = "XenoSplat"


class Bundled(NamedTuple):
    """A bundled Scene: its Source's folder in assets/sources/, the Source's file there, and the Scene file's name in
    scenes/."""
    folder: str
    source: str
    name: str


# BMX Bicycle comes from its .splat, as the Benchmark has always timed it.
BUNDLED = (
    Bundled("BMX Bicycle", "scene.splat", "bmx_bicycle.xsplat"),
    Bundled("R2D2", "scene.ply", "r2d2.xsplat"),
    Bundled("Suzanne", "scene.ply", "suzanne.xsplat"),
    Bundled("The Splat Lab", "scene.ply", "the_splat_lab.xsplat"),
    Bundled("Unicorn Toy Figure", "scene.ply", "unicorn_toy_figure.xsplat"),
)

# The Check title's own Test scenes and broken Scene files, beside it in tests/.
TEST_SCENES = ("faint", "grid", "many", "one_splat", "overlap", "stretched", "surround")
BROKEN = ("broken_info", "broken_layout", "broken_magic", "broken_sizes", "broken_truncated", "broken_version")

# What the screens run needs in tests/scenes/ (viewer/check/screens_run.h): its name there and where it comes from.
# The mixed case checks the browser's order ignores case; notes.txt and the folder sub.xsplat check what it skips.
SCREENS_SCENES = {
    "grid.xsplat": TEST / "grid.xsplat",
    "Many.xsplat": TEST / "many.xsplat",
    "one_splat.xsplat": TEST / "one_splat.xsplat",
    "one_splat.pixels": TEST / "one_splat.pixels",
    "Overlap.XSPLAT": TEST / "overlap.xsplat",
    "Overlap.pixels": TEST / "overlap.pixels",
    "truncated.xsplat": TEST / "broken_truncated.xsplat",
}
SCREENS_TEXT = {"notes.txt": "not a Scene\n", "sub.xsplat/inner.txt": "inside a folder\n"}

# The titles, which the check finds empty or missing alike.
TITLES = ("default.xex", "tests/splat_check.xex")

# What each licence file must hold, so a notice that drops out of one fails the check: XenoSplat's MIT licence, and
# xsdk's with the libxenon and Xenia notices its THIRD_PARTY_NOTICES.md asks every title to ship.
LICENCE_TEXT = {
    "LICENSE.txt": ("MIT License", "Copyright (c) 2026 Matt Rose"),
    "THIRD_PARTY_NOTICES.txt": ("MIT License", "Copyright (c) 2026 Mena", "Copyright (c) 2009, free60.org",
                                "Copyright (c) 2015, Ben Vanik."),
}


class ReleaseError(Exception):
    """A step of the release that failed, with why."""


def version() -> str:
    """The version, from the one place it's set: the viewer's CMake project."""
    found = re.search(r"^project\(splat VERSION (\d+\.\d+\.\d+)", (REPO / "viewer" / "CMakeLists.txt").read_text(),
                      re.MULTILINE)
    if not found:
        raise ReleaseError("viewer/CMakeLists.txt sets no project VERSION")
    return found.group(1)


def xsdk_dir() -> Path:
    """The xsdk checkout the titles build against: XSDK_DIR, or ../xsdk beside the repo."""
    return Path(os.environ.get("XSDK_DIR", REPO.parent / "xsdk")).resolve()


def third_party_notices(xsdk: Path | None) -> bytes:
    """THIRD_PARTY_NOTICES.txt: xsdk's LICENSE and THIRD_PARTY_NOTICES.md, read from the checkout the titles build
    against, so the notices follow xsdk's. Empty with no checkout, as when only the layout's names are wanted."""
    if xsdk is None:
        return b""
    missing = [xsdk / name for name in ("LICENSE", "THIRD_PARTY_NOTICES.md") if not (xsdk / name).is_file()]
    if missing:
        raise ReleaseError("xsdk's licence files are missing:\n  " + "\n  ".join(map(str, missing)))
    return ("XenoSplat's titles link xsdk's libxsdk.a (https://github.com/xenosworks/xsdk). This file holds xsdk's\n"
            "licence and its third-party notices, which xsdk asks every title built with it to ship.\n\n\n"
            "xsdk\n====\n\n" + (xsdk / "LICENSE").read_text() + "\n\n" +
            (xsdk / "THIRD_PARTY_NOTICES.md").read_text()).encode()


def layout(build: Path, scenes: Path, release_version: str, xsdk: Path | None = None) -> dict[str, Path | bytes]:
    """Every file the archive holds, by its name under RELEASE_FOLDER: the file it's copied from, or its contents. The
    check expects the same names, so a file is added to the release here alone."""
    files: dict[str, Path | bytes] = {
        "README.txt": (TEMPLATES / "README.txt").read_text().format(version=release_version,
                                                                    credits=bundled_credits(scenes)).encode(),
        "LICENSE.txt": REPO / "LICENSE",
        "THIRD_PARTY_NOTICES.txt": third_party_notices(xsdk),
        "default.xex": build / "default.xex",
        "scenes/README.txt": TEMPLATES / "scenes_README.txt",
        "tests/README.txt": TEMPLATES / "tests_README.txt",
        "tests/splat_check.xex": build / "splat_check.xex",
        "tests/screens.txt": b"",
    }
    files |= {f"scenes/{scene.name}": scenes / scene.name for scene in BUNDLED}
    files |= {f"tests/{name}.{kind}": TEST / f"{name}.{kind}" for name in TEST_SCENES for kind in ("xsplat", "pixels")}
    files |= {f"tests/{name}.xsplat": TEST / f"{name}.xsplat" for name in BROKEN}
    files |= {f"tests/scenes/{name}": source for name, source in SCREENS_SCENES.items()}
    files |= {f"tests/scenes/{name}": text.encode() for name, text in SCREENS_TEXT.items()}
    return files


def expected_files() -> list[str]:
    """Every file the archive should hold, as its paths."""
    return [f"{RELEASE_FOLDER}/{name}" for name in layout(Path(), Path(), "")]


def run(command: list[str | Path]) -> None:
    """Runs a build step, its output shown; a failure stops the release."""
    print("release:", " ".join(str(part) for part in command), flush=True)
    if subprocess.run(command).returncode != 0:
        raise ReleaseError(f"{command[0]} failed")


def build_titles() -> Path:
    """Both titles, built from scratch in viewer/build-release with no breaks."""
    xsdk = xsdk_dir()
    toolchain = Path(os.environ.get("XSDK_TOOLCHAIN", Path.home() / "xsdk-gcc"))
    build = REPO / "viewer" / "build-release"
    shutil.rmtree(build, ignore_errors=True)
    run(["cmake", "-S", REPO / "viewer", "-B", build, "-G", "Ninja", f"-DCMAKE_TOOLCHAIN_FILE={xsdk}/cmake/xsdk.cmake",
         f"-DXSDK_TOOLCHAIN={toolchain}", "-DCMAKE_BUILD_TYPE=RelWithDebInfo", "-DVIEWER_BREAK="])
    run(["cmake", "--build", build])
    return build


def convert(scene: Bundled, into: Path) -> None:
    """One bundled Scene, from its Source and license.txt, by the converter in converter/, its report in a .log
    beside it."""
    where = SOURCES / scene.folder
    out = into / scene.name
    log = out.with_suffix(".log")
    with log.open("w") as report_file:
        result = subprocess.run([sys.executable, "-m", "splatconv", "convert", where / scene.source, "--info",
                                 where / "license.txt", "-o", out], cwd=REPO / "converter", stdout=report_file,
                                stderr=subprocess.STDOUT)
    if result.returncode != 0:
        raise ReleaseError(f"converting {scene.folder} failed; {log} says why")
    print(f"release: converted {scene.folder} into {scene.name}", flush=True)


def convert_bundled(into: Path) -> None:
    """The five bundled Scenes, side by side, into the folder into."""
    missing = [SOURCES / scene.folder / name for scene in BUNDLED for name in (scene.source, "license.txt")
               if not (SOURCES / scene.folder / name).is_file()]
    if missing:
        raise ReleaseError("the bundled Scenes' Sources are missing:\n  " + "\n  ".join(map(str, missing)))
    with ThreadPoolExecutor() as pool:
        for conversion in [pool.submit(convert, scene, into) for scene in BUNDLED]:
            conversion.result()


def bundled_credits(scenes: Path) -> str:
    """Each bundled Scene's credit, from the Scene info its file carries, so the README says what the file says. Empty
    when there are no Scene files to read, as when only the layout's names are wanted."""
    if not (scenes / BUNDLED[0].name).is_file():
        return ""
    blocks = []
    for scene in BUNDLED:
        info = read_scene_file(scenes / scene.name).info
        lines = [f"  {info['title']} (scenes/{scene.name})"]
        lines += [f"    {label}: {info[key]}" for label, key in (("Author", "author"), ("Source", "source"),
                                                                   ("Licence", "licence")) if key in info]
        blocks.append("\n".join(lines))
    return "\n\n".join(blocks)


def seven_zip() -> str:
    """The 7z command, which writes and unpacks the archive."""
    found = shutil.which("7z")
    if not found:
        raise ReleaseError("7z isn't installed: the archive needs 7-Zip (Fedora's 7zip package)")
    return found


def write_archive(path: Path, files: dict[str, Path | bytes]) -> None:
    """The .7z at path, holding files under RELEASE_FOLDER: staged as a folder, then packed by 7z."""
    path.parent.mkdir(parents=True, exist_ok=True)
    path.unlink(missing_ok=True)  # 7z adds to an archive already there
    with tempfile.TemporaryDirectory() as temporary:
        for name, contents in files.items():
            staged = Path(temporary) / RELEASE_FOLDER / name
            staged.parent.mkdir(parents=True, exist_ok=True)
            staged.write_bytes(contents if isinstance(contents, bytes) else contents.read_bytes())
        result = subprocess.run([seven_zip(), "a", "-t7z", "-mx=9", "-bd", "-bso0", path.resolve(), RELEASE_FOLDER],
                                cwd=temporary)
    if result.returncode != 0:
        raise ReleaseError(f"7z couldn't write {path}")


def check_archive(path: Path) -> list[str]:
    """What's wrong with the archive: expected files missing, titles empty, bundled Scene files the converter's reader
    refuses or that carry no licence, and licence files missing a notice they must hold. Empty for nothing. 7z
    unpacks it, so an older .zip release checks too."""
    if not path.is_file():
        return [f"{path} doesn't exist"]
    with tempfile.TemporaryDirectory() as temporary:
        unpacked = Path(temporary)
        result = subprocess.run([seven_zip(), "x", "-bd", "-bso0", "-y", f"-o{unpacked}", path.resolve()])
        if result.returncode != 0:
            return [f"7z can't unpack {path}"]
        sizes = {file.relative_to(unpacked).as_posix(): file.stat().st_size
                 for file in unpacked.rglob("*") if file.is_file()}
        problems = [f"{name} is missing" for name in expected_files() if name not in sizes]
        problems += [f"{RELEASE_FOLDER}/{title} is empty" for title in TITLES
                     if sizes.get(f"{RELEASE_FOLDER}/{title}") == 0]
        for scene in BUNDLED:
            member = f"{RELEASE_FOLDER}/scenes/{scene.name}"
            if member not in sizes:
                continue
            try:
                info = read_scene_file(unpacked / member).info
            except SceneFileError as error:
                problems.append(f"{member} can't be read: {error}")
                continue
            if not info.get("licence"):
                problems.append(f"{member} has no licence in its Scene info")
        for name, needed in LICENCE_TEXT.items():
            member = f"{RELEASE_FOLDER}/{name}"
            if member in sizes:
                text = (unpacked / member).read_text(errors="replace")
                problems += [f"{member} lacks {phrase!r}" for phrase in needed if phrase not in text]
    return problems


def report(path: Path) -> bool:
    """Checks the archive, printing each problem and a summary; whether it passed."""
    problems = check_archive(path)
    for problem in problems:
        print(f"release: FAIL: {problem}")
    print(f"release: {path}: {len(expected_files())} files expected, {len(BUNDLED)} bundled Scenes; "
          f"{len(problems)} problem{'' if len(problems) == 1 else 's'}")
    return not problems


def release() -> int:
    """Builds, converts, writes and checks the archive; an archive that fails its check is deleted."""
    release_version = version()
    path = DIST / f"XenoSplat-{release_version}.7z"
    seven_zip()  # missing 7z stops the release before the build, not after
    build = build_titles()
    scenes = DIST / "scenes"
    shutil.rmtree(scenes, ignore_errors=True)
    scenes.mkdir(parents=True)
    convert_bundled(scenes)
    write_archive(path, layout(build, scenes, release_version, xsdk_dir()))
    if not report(path):
        path.unlink()
        print("release: the archive failed its check, so it's deleted")
        return 1
    print(f"release: wrote {path}")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--check", type=Path, metavar="ARCHIVE", help="only check an archive already written")
    arguments = parser.parse_args()
    try:
        if arguments.check:
            return 0 if report(arguments.check) else 1
        return release()
    except ReleaseError as error:
        print(f"release: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
