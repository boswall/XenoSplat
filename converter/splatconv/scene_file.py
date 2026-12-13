"""Scene files (.xsplat), version 1. The layout is specified in FORMAT.md beside this package."""

from pathlib import Path

import numpy as np

from splatconv import scene_info
from splatconv.scene import Scene
from splatconv.scene_info import SceneInfoError

MAGIC = b"XSPL"
VERSION = 1
DEFAULT_CHUNK_SIZE = 8192
# The smallest scale stored, metres. Smaller trained scales are far under a pixel from any distance the viewer's near
# plane allows; stored as they are, they stretch their Chunk's log range (R2D2 reaches e^-41) and fall under the
# smallest normal half float (6.1e-5) that the viewer draws with. Measured in ticket 10.
MIN_SCALE = 1e-4

HEADER = np.dtype([
    ("magic", "S4"), ("version", ">u4"), ("splat_count", ">u4"), ("chunk_count", ">u4"),
    ("chunk_size", ">u4"), ("info_bytes", ">u4"),
    ("start_position", ">f4", 3), ("start_target", ">f4", 3),
    ("background", "u1", 4),
    ("bounds_min", ">f4", 3), ("bounds_max", ">f4", 3),
    ("reserved1", ">u4"),
])
CHUNK = np.dtype([
    ("box_min", ">f4", 3), ("box_max", ">f4", 3),
    ("first_splat", ">u4"), ("splat_count", ">u4"),
    ("log_scale_min", ">f4"), ("log_scale_max", ">f4"),
    ("reserved", ">u4", 2),
])
SPLAT = np.dtype([
    ("position", ">u2", 3), ("scale", "u1", 3), ("rotation", "u1", 3), ("colour", "u1", 4),
])
assert HEADER.itemsize == 80 and CHUNK.itemsize == 48 and SPLAT.itemsize == 16

_ROT_RANGE = 1.0 / np.sqrt(2.0)  # the three smallest components of a unit quaternion lie in [-1/sqrt2, 1/sqrt2]


def _padded(info_bytes: int) -> int:
    """The Scene info's bytes and the zeros after it, up to the next 16 bytes."""
    return -(-info_bytes // 16) * 16


def chunks_offset(info_bytes: int) -> int:
    """Where a Scene file's Chunks start: after the header and its Scene info of info_bytes, padded to 16 bytes."""
    return HEADER.itemsize + _padded(info_bytes)


def _splats_offset(info_bytes: int, chunk_count: int) -> int:
    return chunks_offset(info_bytes) + chunk_count * CHUNK.itemsize


class SceneFileError(Exception):
    """A Scene file that doesn't match the format."""


def _unorm8(x: np.ndarray) -> np.ndarray:
    return np.round(np.clip(x, 0.0, 1.0) * 255.0).astype(np.uint8)


def _quantise(x: np.ndarray, lo, hi, levels: int) -> np.ndarray:
    extent = hi - lo
    t = np.divide(x - lo, extent, out=np.zeros_like(x), where=extent > 0)
    return np.round(np.clip(t, 0.0, 1.0) * levels)


def _dequantise(q: np.ndarray, lo, hi, levels: int) -> np.ndarray:
    return lo + q / levels * (hi - lo)


def _encode_rotations(r: np.ndarray) -> np.ndarray:
    """Smallest-three in 24 bits: 2-bit index of the largest component, then the other three as 7 bits each."""
    r = r / np.linalg.norm(r, axis=1, keepdims=True)
    largest = np.argmax(np.abs(r), axis=1)
    r = r * np.where(r[np.arange(len(r)), largest] < 0, -1.0, 1.0)[:, None]
    word = largest.astype(np.uint32) << 21
    for slot in range(3):
        idx = slot + (slot >= largest)
        v = r[np.arange(len(r)), idx]
        q = np.round(np.clip(v / _ROT_RANGE, -1.0, 1.0) * 63.0 + 64.0).astype(np.uint32)
        word |= q << (14 - 7 * slot)
    return np.stack([(word >> 16) & 0xFF, (word >> 8) & 0xFF, word & 0xFF], axis=1).astype(np.uint8)


def _decode_rotations(b: np.ndarray) -> np.ndarray:
    word = (b[:, 0].astype(np.uint32) << 16) | (b[:, 1].astype(np.uint32) << 8) | b[:, 2]
    largest = (word >> 21) & 3
    n = len(b)
    r = np.zeros((n, 4))
    rows = np.arange(n)
    for slot in range(3):
        q = (word >> (14 - 7 * slot)) & 0x7F
        idx = slot + (slot >= largest)
        r[rows, idx] = (q.astype(np.float64) - 64.0) / 63.0 * _ROT_RANGE
    r[rows, largest] = np.sqrt(np.maximum(0.0, 1.0 - np.sum(r * r, axis=1)))
    return r


def write_scene_file(scene: Scene, path: Path, chunk_size: int = DEFAULT_CHUNK_SIZE) -> None:
    """Writes a Scene as a Scene file, with its Scene info, cutting Chunks of chunk_size Splats in the Scene's order."""
    n = len(scene)
    if n == 0:
        raise SceneFileError("a Scene file needs at least one Splat")
    try:
        info = scene_info.encode(scene.info)
    except SceneInfoError as e:
        raise SceneFileError(str(e)) from None
    chunk_count = -(-n // chunk_size)
    positions = np.asarray(scene.positions, dtype=np.float64)
    log_scales = np.log(np.maximum(np.asarray(scene.scales, dtype=np.float64), MIN_SCALE))

    header = np.zeros(1, HEADER)
    header["magic"] = MAGIC
    header["version"] = VERSION
    header["splat_count"] = n
    header["chunk_count"] = chunk_count
    header["chunk_size"] = chunk_size
    header["info_bytes"] = len(info)
    header["start_position"] = scene.start_position
    header["start_target"] = scene.start_target
    header["background"][0, :3] = _unorm8(np.asarray(scene.background))
    header["bounds_min"] = positions.min(axis=0)
    header["bounds_max"] = positions.max(axis=0)

    chunks = np.zeros(chunk_count, CHUNK)
    splats = np.zeros(n, SPLAT)
    for c in range(chunk_count):
        s = slice(c * chunk_size, min(n, (c + 1) * chunk_size))
        # Quantise against the values as stored (float32), so that decoding reproduces the same grid.
        lo = positions[s].min(axis=0).astype(np.float32).astype(np.float64)
        hi = positions[s].max(axis=0).astype(np.float32).astype(np.float64)
        log_scale_lo = np.float64(np.float32(log_scales[s].min()))
        log_scale_hi = np.float64(np.float32(log_scales[s].max()))
        chunks[c] = (lo, hi, s.start, s.stop - s.start, log_scale_lo, log_scale_hi, (0, 0))
        splats["position"][s] = _quantise(positions[s], lo, hi, 65535)
        splats["scale"][s] = _quantise(log_scales[s], log_scale_lo, log_scale_hi, 255)
    splats["rotation"] = _encode_rotations(np.asarray(scene.rotations, dtype=np.float64))
    splats["colour"][:, :3] = _unorm8(np.asarray(scene.colours))
    splats["colour"][:, 3] = _unorm8(np.asarray(scene.opacities))

    padding = bytes(_padded(len(info)) - len(info))
    Path(path).write_bytes(header.tobytes() + info + padding + chunks.tobytes() + splats.tobytes())


def read_scene_file(path: Path) -> Scene:
    """Reads a Scene file back into a Scene, checking magic, version, Scene info and sizes."""
    data = Path(path).read_bytes()
    if len(data) < HEADER.itemsize:
        raise SceneFileError(f"{path}: shorter than the header")
    header = np.frombuffer(data, HEADER, count=1)[0]
    if header["magic"] != MAGIC:
        raise SceneFileError(f"{path}: wrong magic {header['magic']!r}")
    if header["version"] != VERSION:
        raise SceneFileError(f"{path}: version {header['version']}, expected {VERSION}")
    n, chunk_count, chunk_size = int(header["splat_count"]), int(header["chunk_count"]), int(header["chunk_size"])
    if n == 0 or chunk_size == 0 or chunk_count != -(-n // chunk_size):
        raise SceneFileError(f"{path}: {n} Splats in Chunks of {chunk_size} can't make {chunk_count} Chunks")
    info_bytes = int(header["info_bytes"])
    if info_bytes == 0:
        raise SceneFileError(f"{path}: no Scene info, as in the layout before it; convert the Source again")
    if info_bytes > scene_info.MAX_BYTES:
        raise SceneFileError(f"{path}: Scene info of {info_bytes} bytes, over the {scene_info.MAX_BYTES} a Scene "
                             "file holds")
    if len(data) < chunks_offset(info_bytes):
        raise SceneFileError(f"{path}: Scene info of {info_bytes} bytes runs past the file's end")
    try:
        info = scene_info.decode(data[HEADER.itemsize:HEADER.itemsize + info_bytes])
    except SceneInfoError as e:
        raise SceneFileError(f"{path}: {e}") from None
    if any(data[HEADER.itemsize + info_bytes:chunks_offset(info_bytes)]):
        raise SceneFileError(f"{path}: the padding after the Scene info isn't zeros")
    expected = _splats_offset(info_bytes, chunk_count) + n * SPLAT.itemsize
    if len(data) != expected:
        raise SceneFileError(f"{path}: {len(data)} bytes, the header says {expected}")

    chunks = np.frombuffer(data, CHUNK, count=chunk_count, offset=chunks_offset(info_bytes))
    for c, chunk in enumerate(chunks):
        first, count = int(chunk["first_splat"]), int(chunk["splat_count"])
        if first != c * chunk_size or count != min(chunk_size, n - first):
            raise SceneFileError(f"{path}: Chunk {c} holds Splats {first} to {first + count}, "
                                 f"not {c * chunk_size} to {min(n, (c + 1) * chunk_size)}")
    splats = np.frombuffer(data, SPLAT, count=n, offset=_splats_offset(info_bytes, chunk_count))
    positions = np.zeros((n, 3))
    scales = np.zeros((n, 3))
    for chunk in chunks:
        s = slice(int(chunk["first_splat"]), int(chunk["first_splat"]) + int(chunk["splat_count"]))
        lo, hi = chunk["box_min"].astype(np.float64), chunk["box_max"].astype(np.float64)
        positions[s] = _dequantise(splats["position"][s].astype(np.float64), lo, hi, 65535)
        scales[s] = np.exp(_dequantise(splats["scale"][s].astype(np.float64),
                                       np.float64(chunk["log_scale_min"]), np.float64(chunk["log_scale_max"]), 255))
    return Scene(
        positions=positions,
        scales=scales,
        rotations=_decode_rotations(splats["rotation"]),
        colours=splats["colour"][:, :3] / 255.0,
        opacities=splats["colour"][:, 3] / 255.0,
        start_position=header["start_position"].astype(np.float64),
        start_target=header["start_target"].astype(np.float64),
        background=header["background"][:3] / 255.0,
        info=info,
    )
