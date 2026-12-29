"""Shared portable content helpers for prepared game files."""
import shutil
import struct
from hashlib import sha256

ADDON = "SILENTHILLBOOKD1"
DLC_HASH = "06a0d3a765df8dbd2106d709cfe9e19a01cd318b02fd5235c43d19da0c36b582"


def _remove_duplicate_english(app, english):
    """US 1.00 level archives can shadow the selected language.pod entry."""
    key = b"world\\en\\global.txt\0"
    for path in app.iterdir():
        if not path.name.lower().startswith("pp2") or path.suffix.lower() != ".pod":
            continue
        with path.open("rb") as f:
            header = f.read(276)
            if len(header) < 276 or header[:4] != b"POD5":
                continue
            count, = struct.unpack_from("<I", header, 88)
            index, _, size = struct.unpack_from("<III", header, 264)
            names = index + 32 * count
            if names + size > path.stat().st_size:
                continue
            f.seek(names)
            offset = f.read(size).find(key)
            if offset < 0:
                continue
            f.seek(index)
            for name, length, start, *_ in struct.iter_unpack("<8I", f.read(32 * count)):
                if name == offset:
                    f.seek(start)
                    if length != len(english) or f.read(length) != english:
                        raise ValueError(f"Unexpected English text in {path.name}")
                    break
            else:
                continue
        # Rename only the duplicate directory entry in the installed copy.
        # Replace the file so a hard-linked source always stays untouched.
        tmp = path.with_suffix(".pod.tmp")
        with path.open("rb") as src, tmp.open("xb") as out:
            shutil.copyfileobj(src, out)
            out.seek(names + offset + len(b"world\\"))
            out.write(b"ex")
        tmp.replace(path)


def prepare_text(app, fs):
    """Point US fallback text at a translation from the same local archive."""
    path = next((p for p in app.iterdir() if p.name.lower() == "language.pod"), None)
    if not path:
        raise ValueError("Missing language.pod in the game backup")
    data = path.read_bytes()
    if len(data) < 276 or data[:4] != b"POD5":
        raise ValueError("Expected a POD5 language.pod")
    count, = struct.unpack_from("<I", data, 88)
    index, _, names_size = struct.unpack_from("<III", data, 264)
    names = index + 28 * count
    if index < 276 or names + names_size != len(data):
        raise ValueError("Unexpected language.pod directory")
    entries = {}
    for pos in range(index, names, 28):
        name, size, start = struct.unpack_from("<III", data, pos)
        if name >= names_size or start + size > index:
            raise ValueError("Invalid language.pod entry")
        key = data[names + name:data.index(b"\0", names + name)].decode("ascii")
        entries[key] = pos
    table = "global1.txt" if "world\\en\\global1.txt" in entries else "global.txt"
    def entry(code):
        key = f"world\\{code}\\{table}"
        if key not in entries:
            raise ValueError(f"Missing {key} in language.pod")
        return entries[key]

    target = entry("en")
    fs.mkdir(parents=True, exist_ok=True)
    for code in ("de", "it", "ja"):
        source = entry(code)
        localized = bytearray(data)
        localized[target + 4:target + 28] = data[source + 4:source + 28]
        (fs / f"language_{code}.pod").write_bytes(localized)
    if table == "global.txt":
        size, start = struct.unpack_from("<II", data, target + 4)
        _remove_duplicate_english(app, data[start:start + size])
