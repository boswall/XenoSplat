"""Expected-pixels files (.pixels), version 1: a Reference render cut down to the pixels a check run reads back. The
layout is specified in FORMAT.md beside this package."""

from dataclasses import dataclass, field
from pathlib import Path

import numpy as np

from splatconv.camera import Camera

MAGIC = b"XPIX"
VERSION = 1

HEADER = np.dtype([
    ("magic", "S4"), ("version", ">u4"), ("width", ">u4"), ("height", ">u4"),
    ("eye", ">f4", 3), ("target", ">f4", 3),
    ("fov_y", ">f4"), ("near", ">f4"), ("far", ">f4"),
    ("tolerance", ">u4"), ("pixel_count", ">u4"), ("reserved", ">u4"),
])
PIXEL = np.dtype([("x", ">u2"), ("y", ">u2"), ("rgb", "u1", 3), ("reserved", "u1")])
assert HEADER.itemsize == 64 and PIXEL.itemsize == 8


@dataclass
class ExpectedPixel:
    """A pixel to check: column and row from the top left, and its expected 8-bit colour."""

    x: int
    y: int
    rgb: tuple[int, int, int]


@dataclass
class ExpectedPixels:
    """The camera a check run draws from, how far each channel may stray, and the pixels it checks."""

    camera: Camera
    tolerance: int
    pixels: list[ExpectedPixel] = field(default_factory=list)


class ExpectedPixelsError(Exception):
    """An expected-pixels file that doesn't match the format."""


def write_expected_pixels(expected: ExpectedPixels, path: Path) -> None:
    """Writes the camera, tolerance and pixels as an expected-pixels file."""
    camera = expected.camera
    header = np.zeros(1, HEADER)
    header["magic"] = MAGIC
    header["version"] = VERSION
    header["width"] = camera.width
    header["height"] = camera.height
    header["eye"] = camera.eye
    header["target"] = camera.target
    header["fov_y"] = camera.fov_y
    header["near"] = camera.near
    header["far"] = camera.far
    header["tolerance"] = expected.tolerance
    header["pixel_count"] = len(expected.pixels)
    pixels = np.zeros(len(expected.pixels), PIXEL)
    for i, pixel in enumerate(expected.pixels):
        pixels[i] = (pixel.x, pixel.y, pixel.rgb, 0)
    Path(path).write_bytes(header.tobytes() + pixels.tobytes())


def read_expected_pixels(path: Path) -> ExpectedPixels:
    """Reads an expected-pixels file, checking magic, version and length."""
    data = Path(path).read_bytes()
    if len(data) < HEADER.itemsize:
        raise ExpectedPixelsError(f"{path}: shorter than the header")
    header = np.frombuffer(data, HEADER, count=1)[0]
    if header["magic"] != MAGIC:
        raise ExpectedPixelsError(f"{path}: wrong magic {header['magic']!r}")
    if header["version"] != VERSION:
        raise ExpectedPixelsError(f"{path}: version {header['version']}, expected {VERSION}")
    n = int(header["pixel_count"])
    expected = HEADER.itemsize + n * PIXEL.itemsize
    if len(data) != expected:
        raise ExpectedPixelsError(f"{path}: {len(data)} bytes, the header says {expected}")
    pixels = np.frombuffer(data, PIXEL, count=n, offset=HEADER.itemsize)
    camera = Camera(eye=header["eye"].astype(np.float64), target=header["target"].astype(np.float64),
                    fov_y=float(header["fov_y"]), near=float(header["near"]), far=float(header["far"]),
                    width=int(header["width"]), height=int(header["height"]))
    return ExpectedPixels(camera=camera, tolerance=int(header["tolerance"]),
                          pixels=[ExpectedPixel(int(p["x"]), int(p["y"]), tuple(int(c) for c in p["rgb"]))
                                  for p in pixels])
