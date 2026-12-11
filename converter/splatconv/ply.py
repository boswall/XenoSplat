"""Training-layout .ply Sources, as 3DGS trainers write them."""

from pathlib import Path

import numpy as np

from splatconv.scene import Scene

# Degree-0 spherical-harmonic basis constant: base colour = 0.5 + SH_C0 * f_dc.
SH_C0 = 0.28209479177387814

_PLY_TYPES = {
    "char": "i1", "int8": "i1", "uchar": "u1", "uint8": "u1",
    "short": "i2", "int16": "i2", "ushort": "u2", "uint16": "u2",
    "int": "i4", "int32": "i4", "uint": "u4", "uint32": "u4",
    "float": "f4", "float32": "f4", "double": "f8", "float64": "f8",
}

# The properties a training .ply carries for each Splat, degree-0 SH only, in the order write_ply writes them.
TRAINING_PROPERTIES = ["x", "y", "z", "nx", "ny", "nz", "f_dc_0", "f_dc_1", "f_dc_2", "opacity",
                       "scale_0", "scale_1", "scale_2", "rot_0", "rot_1", "rot_2", "rot_3"]
# Normals are unused, so a Source may leave them out.
_REQUIRED = [n for n in TRAINING_PROPERTIES if n not in ("nx", "ny", "nz")]


class SourceError(Exception):
    """A Source the converter can't read."""


def unit_rotations(path: Path, rotations: np.ndarray) -> np.ndarray:
    """A Source's rotations (N, 4) scaled to unit length; a zero rotation can't be, so it's refused."""
    norms = np.linalg.norm(rotations, axis=1, keepdims=True)
    if np.any(norms == 0):
        raise SourceError(f"{path}: Splat {int(np.argmax(norms[:, 0] == 0))} has a zero rotation")
    return rotations / norms


def read_ply(path: Path) -> Scene:
    """Reads a training .ply: undoes logit opacity (or takes opacity_linear as it is), log scale and the SH base
    colour; drops higher SH bands."""
    data = Path(path).read_bytes()
    end = data.find(b"end_header\n")
    if not data.startswith(b"ply\n") or end < 0:
        raise SourceError(f"{path}: not a .ply file")
    header = data[:end].decode("ascii").splitlines()
    body = data[end + len(b"end_header\n"):]

    fmt = None
    count = None
    props: list[tuple[str, str]] = []
    in_vertex = False
    for line in header[1:]:
        words = line.split()
        if not words or words[0] in ("comment", "obj_info"):
            continue
        if words[0] == "format":
            fmt = words[1]
        elif words[0] == "element":
            in_vertex = words[1] == "vertex"
            if in_vertex:
                count = int(words[2])
            elif count is None:
                raise SourceError(f"{path}: an element comes before 'vertex'")
        elif words[0] == "property" and in_vertex:
            if words[1] == "list":
                raise SourceError(f"{path}: list properties on vertices aren't supported")
            if words[1] not in _PLY_TYPES:
                raise SourceError(f"{path}: unknown property type {words[1]}")
            props.append((words[2], _PLY_TYPES[words[1]]))

    if fmt not in ("binary_little_endian", "binary_big_endian"):
        raise SourceError(f"{path}: format {fmt} isn't supported (binary only)")
    if count is None:
        raise SourceError(f"{path}: no vertex element")
    names = [n for n, _ in props]
    # Some exporters write the opacity already undone, as opacity_linear; either one will do.
    missing = [n if n != "opacity" else "opacity (or opacity_linear)" for n in _REQUIRED
               if n not in names and not (n == "opacity" and "opacity_linear" in names)]
    if missing:
        raise SourceError(f"{path}: missing properties {', '.join(missing)}")

    order = "<" if fmt == "binary_little_endian" else ">"
    dtype = np.dtype([(n, order + t) for n, t in props])
    if len(body) < count * dtype.itemsize:
        raise SourceError(f"{path}: truncated: {count} Splats need {count * dtype.itemsize} bytes")
    v = np.frombuffer(body, dtype=dtype, count=count)

    def cols(*ns):
        return np.stack([v[n].astype(np.float64) for n in ns], axis=1)

    rotations = unit_rotations(path, cols("rot_0", "rot_1", "rot_2", "rot_3"))
    return Scene(
        positions=cols("x", "y", "z"),
        scales=np.exp(cols("scale_0", "scale_1", "scale_2")),
        rotations=rotations,
        colours=np.clip(0.5 + SH_C0 * cols("f_dc_0", "f_dc_1", "f_dc_2"), 0.0, 1.0),
        opacities=(1.0 / (1.0 + np.exp(-v["opacity"].astype(np.float64))) if "opacity" in names
                   else np.clip(v["opacity_linear"].astype(np.float64), 0.0, 1.0)),
    )


def write_ply(scene: Scene, path: Path) -> None:
    """Writes a Scene as a training-layout .ply (degree-0 SH only), the inverse of read_ply."""
    n = len(scene)
    v = np.zeros(n, dtype=[(name, "<f4") for name in TRAINING_PROPERTIES])
    for i, axis in enumerate("xyz"):
        v[axis] = scene.positions[:, i]
        v[f"scale_{i}"] = np.log(scene.scales[:, i])
        v[f"f_dc_{i}"] = (scene.colours[:, i] - 0.5) / SH_C0
    for i in range(4):
        v[f"rot_{i}"] = scene.rotations[:, i]
    o = np.clip(scene.opacities, 1e-6, 1 - 1e-6)
    v["opacity"] = np.log(o / (1 - o))
    header = "ply\nformat binary_little_endian 1.0\nelement vertex %d\n" % n
    header += "".join(f"property float {name}\n" for name in TRAINING_PROPERTIES) + "end_header\n"
    Path(path).write_bytes(header.encode("ascii") + v.tobytes())
