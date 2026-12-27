"""Brand the pinned unsigned Windows bootstrap without rebuilding its sandbox."""
import ctypes as ct
from ctypes import wintypes as win
import hashlib
from math import ceil
import os
from pathlib import Path
from struct import pack
import tempfile
import zlib

from toolchain import ROOT, WORK

# Only edit the known unsigned bootstrap. Review resource IDs on CEF upgrades.
BOOTSTRAP_SHA256 = "27bd482a2feeb8ebf785f496511b6ae0b0ce5461411f8df5c37a504873ec9d7d"
VERSION = (0, 2, 0, 0)
# Same two closed cubic paths as Canvas::Mark in native/art.cpp.
DROP = [(.54, 0), (.49, .18), (.95, .39), (.92, .64), (.89, 1.08),
        (.24, 1.13), (.1, .78), (-.04, .44), (.36, .22), (.54, 0)]
CURVE = [(.17, .75), (.36, .76), (.51, .55), (.57, .34),
         (.75, .68), (.51, .96), (.17, .75)]


def project_path(path):
    resolved = path.resolve()
    if not resolved.is_relative_to(ROOT):
        raise ValueError("Expected a project-local path")
    return resolved


def staging():
    scratch = project_path(WORK)
    temp = Path(os.environ.get("TEMP", str(scratch / "tmp"))).resolve()
    if not temp.is_relative_to(scratch):
        temp = project_path(scratch / "tmp")
    temp.mkdir(parents=True, exist_ok=True)
    return tempfile.TemporaryDirectory(prefix="blood-", dir=temp)


def _coverage(path, size):
    """Scan-convert at 4x in both directions for antialiased edges."""
    scale = 4 * size
    rows = [[] for _ in range(scale)]
    x, y = path[0]
    for i in range(0, len(path) - 1, 3):
        points = path[i:i + 4]
        for step in range(1, 65):
            t = step / 64
            u = 1 - t
            weights = (u**3, 3*u*u*t, 3*u*t*t, t**3)
            a, b = (sum(v*w for v, w in zip(axis, weights)) for axis in zip(*points))
            top, bottom = sorted((ceil(y*scale - .5), ceil(b*scale - .5)))
            for line in range(max(0, top), min(bottom, scale)):
                edge = x*scale + (line + .5 - y*scale) * (a-x) / (b-y)
                rows[line].append(ceil(edge - .5))
            x, y = a, b

    alpha = bytearray(size * size)
    for line, edges in enumerate(rows):
        edges.sort()
        offset = (line // 4) * size
        for left, right in zip(edges[::2], edges[1::2]):
            for pixel in range(max(0, left), min(scale, right)):
                alpha[offset + pixel // 4] += 1
    return alpha


def _icon(size):
    def chunk(tag, data):
        return pack(">I", len(data)) + tag + data + pack(">I", zlib.crc32(tag + data))

    rgba = bytearray()
    for index, (total, shadow) in enumerate(zip(_coverage(DROP, size), _coverage(CURVE, size))):
        if index % size == 0:
            rgba.append(0)  # PNG row filter.
        if not total:
            rgba.extend(b"\0\0\0\0")
            continue
        weight = min(total, shadow) / total
        rgba.extend((round(250 - weight*110), round(62 - weight*46),
                     round(87 - weight*40), round(total*255/16)))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(rgba, 9)) + chunk(b"IEND", b""))


def _version_info():
    def utf16(text):
        return (text + "\0").encode("utf-16le")

    def align(data):
        return data + bytes(-len(data) % 4)

    def node(key, value=b"", children=(), binary=False):
        length = len(value) if binary else len(value) // 2
        block = align(pack("<HHH", 0, length, not binary) + utf16(key)) + value
        for child in children:
            block = align(block) + child
        return pack("<H", len(block)) + block[2:]

    major, minor, patch, build = VERSION
    numbers = (major << 16 | minor, patch << 16 | build)
    fixed = pack("<13I", 0xFEEF04BD, 0x10000, *numbers, *numbers, 0x3F, 0, 0x40004, 1, 0, 0, 0)
    version = ".".join(map(str, VERSION))
    fields = {
        "FileDescription": "Blood Browser", "FileVersion": version, "InternalName": "Blood",
        "OriginalFilename": "Blood.exe", "ProductName": "Blood Browser", "ProductVersion": version,
        "LegalCopyright": "Copyright (C) 2026 The Chromium Embedded Framework Authors",
    }
    table = node("040904B0", children=[node(k, utf16(v)) for k, v in fields.items()])
    translation = node("Translation", pack("<HH", 1033, 1200), binary=True)
    return node("VS_VERSION_INFO", fixed, [node("StringFileInfo", children=[table]),
                                          node("VarFileInfo", children=[translation])], binary=True)


def _update(exe):
    kernel = ct.WinDLL("kernel32", use_last_error=True)
    begin, update, end = kernel.BeginUpdateResourceW, kernel.UpdateResourceW, kernel.EndUpdateResourceW
    begin.argtypes, begin.restype = [win.LPCWSTR, win.BOOL], win.HANDLE
    update.argtypes = [win.HANDLE, ct.c_void_p, ct.c_void_p, win.WORD, ct.c_void_p, win.DWORD]
    end.argtypes = [win.HANDLE, win.BOOL]
    handle = begin(str(exe), False)  # Retain manifest, dialogs, strings and CEF data.
    if not handle:
        raise ct.WinError(ct.get_last_error())

    def put(kind, name, data):
        if not update(handle, kind, name, 1033, data, len(data)):
            raise ct.WinError(ct.get_last_error())

    try:
        sizes = (16, 20, 24, 32, 40, 48, 64, 128, 256)
        group = pack("<HHH", 0, 1, len(sizes))
        for identifier, size in enumerate(sizes, 1):
            data = _icon(size)
            put(3, identifier, data)
            group += pack("<BBBBHHIH", size % 256, size % 256, 0, 0, 1, 32, len(data), identifier)
        put(14, 101, group)
        put(14, 32512, group)
        put(16, 1, _version_info())
    except BaseException:
        end(handle, True)
        raise
    if not end(handle, False):
        raise ct.WinError(ct.get_last_error())


def brand(source: Path, target: Path):
    """Publish a branded copy only after the resource transaction succeeds."""
    source = project_path(source)
    project_path(target)
    if target.exists() and source.samefile(target):
        raise ValueError("Brand a copy of the CEF bootstrap")
    data = source.read_bytes()
    if hashlib.sha256(data).hexdigest() != BOOTSTRAP_SHA256:
        raise ValueError("Unexpected CEF bootstrap, check the pinned release and its resources")
    with staging() as folder:
        exe = Path(folder) / "Blood.exe"
        exe.write_bytes(data)
        _update(exe)
        if (target.is_file() and target.stat().st_size == exe.stat().st_size
                and target.read_bytes() == exe.read_bytes()):
            return
        exe.replace(target)
