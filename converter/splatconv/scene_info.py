"""Scene info: what a Scene file says about where its Scene came from, as FORMAT.md lays it out. UTF-8 text, one
`key: value` a line; a value continues onto lines that start with a space."""

import re
from datetime import date
from pathlib import Path

from splatconv import __version__

# The most bytes of Scene info a Scene file holds.
MAX_BYTES = 4096
# The keys this converter writes, in the order it writes them. Readers keep any other key and ignore it.
KEYS = ("title", "author", "source", "licence", "attribution", "changes", "converted", "converter", "source_file")
# The keys a Scene's maker gives, from a license.txt or options; the converter writes the rest itself.
GIVEN_KEYS = KEYS[:5]

_KEY = re.compile(r"[a-z_]+")


class SceneInfoError(ValueError):
    """Scene info that can't be written, or bytes that aren't Scene info."""


def encode(info: dict[str, str]) -> bytes:
    """The Scene info as a Scene file holds it: each key in the order given, each line ended by a newline."""
    if not info:
        raise SceneInfoError("a Scene file needs Scene info")
    lines = []
    for key, value in info.items():
        if not _KEY.fullmatch(key):
            raise SceneInfoError(f"Scene info key {key!r} isn't lower-case letters and underscores")
        if "\0" in value or "\r" in value:
            raise SceneInfoError(f"Scene info {key} holds a NUL or carriage return")
        try:
            value.encode("utf-8")
        except UnicodeEncodeError:
            raise SceneInfoError(f"Scene info {key} can't be written as UTF-8") from None
        first, *rest = value.split("\n")
        lines.append(f"{key}: {first}")
        lines += [f" {line}" for line in rest]
    data = "".join(f"{line}\n" for line in lines).encode("utf-8")
    if len(data) > MAX_BYTES:
        raise SceneInfoError(f"Scene info is {len(data):,} bytes, over the {MAX_BYTES:,} a Scene file holds")
    return data


def for_scene(source: Path, given: dict[str, str], today: date) -> dict[str, str]:
    """The Scene info the converter writes: the fields given, then the converter's own: what it changed, when, which
    version, and from which file."""
    info = {key: given[key] for key in GIVEN_KEYS if given.get(key)}
    info["changes"] = (f"Converted for the Xbox 360 by splatconv {__version__}: view-dependent colour removed, "
                       "quantised to 16 bytes a Splat.")
    info["converted"] = today.isoformat()
    info["converter"] = f"splatconv {__version__}"
    info["source_file"] = Path(source).name
    return info


# What superspl.at's license.txt calls each field it gives, and the Scene info key it goes to. License URL joins the
# licence.
_LICENSE_TXT = {"Title": "title", "Author": "author", "Source": "source", "License": "licence"}


def read_license_txt(path: Path) -> dict[str, str]:
    """The Scene info a superspl.at license.txt gives: its Title, Author, Source, and License with its License URL.
    Other lines are ignored."""
    given = {}
    for line in Path(path).read_text(encoding="utf-8").splitlines():
        name, colon, value = line.partition(":")
        if colon and value.strip():
            given[name.strip()] = value.strip()
    info = {key: given[name] for name, key in _LICENSE_TXT.items() if name in given}
    if "License URL" in given:
        info["licence"] = f"{info['licence']}, {given['License URL']}" if "licence" in info else given["License URL"]
    return info


def decode(data: bytes) -> dict[str, str]:
    """The Scene info in data, every key kept; SceneInfoError for bytes that aren't Scene info."""
    try:
        text = data.decode("utf-8")
    except UnicodeDecodeError as e:
        raise SceneInfoError(f"Scene info isn't UTF-8 (byte {e.start})") from None
    if "\0" in text or "\r" in text:
        raise SceneInfoError("Scene info holds a NUL or carriage return")
    if not text.endswith("\n"):
        raise SceneInfoError("Scene info's last line has no newline")
    info: dict[str, str] = {}
    key = None
    for number, line in enumerate(text[:-1].split("\n"), 1):
        if line.startswith(" ") and key is not None:
            info[key] += "\n" + line[1:]
            continue
        name, colon, value = line.partition(": ")
        if not colon or not _KEY.fullmatch(name):
            raise SceneInfoError(f"Scene info line {number} isn't `key: value`")
        key = name
        info[key] = value
    return info
