#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Prepare a read-only Aster library from trusted local pictures and short clips."""
import argparse
from contextlib import contextmanager
import os
from pathlib import Path
import stat
import struct
import subprocess
from tempfile import TemporaryDirectory

MAGIC = b"ASTMED01"
SECTOR = 512
ENTRY = struct.Struct("<40sIIIIII")
CAPACITY = 32
DATA = SECTOR + CAPACITY * ENTRY.size
MAX_DISK = 1 << 30
MAX_FRAMES = 7200
PICTURES = {".jpg": "JPEG", ".jpeg": "JPEG", ".png": "PNG", ".bmp": "BMP",
            ".webp": "WEBP", ".gif": "GIF"}
CLIPS = {".mp4": "mov", ".mov": "mov", ".m4v": "mov", ".mkv": "matroska",
         ".webm": "matroska", ".gif": "gif"}


def check_name(name, names):
    if (not 1 <= len(name) <= 39 or not name.isascii() or not name.isprintable()
            or "/" in name or "\\" in name or name in (".", "..") or name in names):
        raise ValueError(f"Choose a unique printable ASCII basename of 1 to 39 characters: {name!r}")
    names.add(name)


@contextmanager
def regular_input(path, limit):
    info = path.lstat()
    if not stat.S_ISREG(info.st_mode) or not 0 < info.st_size <= limit:
        raise ValueError(f"Expected a regular file of 1 to {limit} bytes")
    flags = os.O_RDONLY | getattr(os, "O_NOFOLLOW", 0) | getattr(os, "O_NONBLOCK", 0)
    fd = os.open(path, flags | getattr(os, "O_BINARY", 0))
    # Keep Python's position and the descriptor inherited by FFmpeg in sync.
    with os.fdopen(fd, "rb", buffering=0) as src:
        opened = os.fstat(src.fileno())
        if not os.path.samestat(info, opened) or opened.st_size != info.st_size:
            raise ValueError("Input changed before opening")
        yield src, opened.st_size


def validate(path):
    """Check all ranges using just the index. Launching needs no codec libraries."""
    with regular_input(path, MAX_DISK) as (src, size):
        if size <= DATA or size % SECTOR:
            raise ValueError("Expected a sector-aligned library")
        header = src.read(DATA)
    if len(header) != DATA or header[:8] != MAGIC:
        raise ValueError("Unknown library format")
    count, = struct.unpack_from("<I", header, 8)
    if not 1 <= count <= CAPACITY:
        raise ValueError("Expected 1 to 32 library items")
    names = set()
    items = []
    end = DATA
    for i in range(count):
        raw, w, h, frames, fps, offset, length = ENTRY.unpack_from(header, SECTOR + i * ENTRY.size)
        name, nul, padding = raw.partition(b"\0")
        name = name.decode("ascii")
        check_name(name, names)
        if (not nul or any(padding) or not 1 <= w <= 640 or not 1 <= h <= 360
                or not 1 <= frames <= MAX_FRAMES or fps > 24 or (frames == 1) != (fps == 0)
                or offset != end or length != w * h * 2 * frames or offset + length > size):
            raise ValueError(f"Invalid library entry for {name!r}")
        end += length
        items.append((name, w, h, frames, fps))
    if size - end >= SECTOR:
        raise ValueError("Unexpected data after library")
    return items


def picture(src, dst, kind):
    try:
        from PIL import Image, ImageOps
    except ImportError as exc:
        raise ValueError("Install Pillow to import pictures") from exc
    try:
        with Image.open(src, formats=[kind]) as image:
            if image.width * image.height > 36_000_000:
                raise ValueError("Picture exceeds 36 megapixels")
            if getattr(image, "is_animated", False):
                if kind == "GIF":
                    return None  # Use the same frame timing and limits as a clip.
                raise ValueError("Convert this animation to a GIF or video first")
            image = ImageOps.exif_transpose(image)
            image.thumbnail((640, 360), Image.Resampling.LANCZOS)
            rgba = image.convert("RGBA")
    except Image.DecompressionBombError as exc:
        raise ValueError("Picture exceeds the pixel limit") from exc
    rgb = Image.new("RGB", rgba.size, "black")
    rgb.paste(rgba, mask=rgba.getchannel("A"))
    w, h = rgb.size
    if dst.tell() + w * h * 2 > MAX_DISK:
        raise ValueError("Library exceeds 1 GiB")
    pixels = bytearray()
    for r, g, b in struct.iter_unpack("BBB", rgb.tobytes()):
        pixels.extend(((r >> 3) << 11 | (g >> 2) << 5 | (b >> 3)).to_bytes(2, "little"))
    dst.write(pixels)
    return w, h, 1, 0


def clip(src, dst, demuxer, fps):
    w, h = 320, 180
    stride = w * h * 2
    start = dst.tell()
    limit = min(MAX_FRAMES, (MAX_DISK - start) // stride)
    if limit < 1:
        raise ValueError("Library exceeds 1 GiB")
    # The fd protocol allows seeking in ordinary MP4s with a trailing index.
    # The filename never reaches FFmpeg. Force the demuxer, allow only the
    # inherited input descriptor and let no playlist or external track open.
    filters = (f"fps={fps},scale='max(2,trunc(min(320,180*dar)/2)*2)':"
               "'max(2,trunc(min(180,320/dar)/2)*2)',setsar=1,pad=320:180:(ow-iw)/2:(oh-ih)/2")
    command = [
        "ffmpeg", "-nostdin", "-loglevel", "error", "-xerror", "-max_alloc", "134217728",
        "-filter_threads", "1", "-threads", "2", "-max_pixels", "16777216", "-max_streams", "32",
        "-protocol_whitelist", "fd", "-f", demuxer, "-i", "fd:",
        "-map", "0:V:0", "-an", "-sn", "-dn", "-vf", filters, "-pix_fmt", "rgb565le",
        "-threads", "1", "-frames:v", str(limit + 1), "-f", "rawvideo", "pipe:1",
    ]
    src.seek(0)
    dst.flush()
    try:
        subprocess.run(command, stdin=src, stdout=dst, check=True, timeout=120)
    except FileNotFoundError as exc:
        raise ValueError("Install FFmpeg with fd protocol support to import clips") from exc
    except subprocess.TimeoutExpired as exc:
        raise ValueError("Clip import exceeded 120 seconds") from exc
    except subprocess.CalledProcessError as exc:
        raise ValueError("Could not decode clip. Check the format and FFmpeg fd support") from exc
    frames, extra = divmod(dst.seek(0, os.SEEK_END) - start, stride)
    if extra or not frames:
        raise ValueError("No complete video frames")
    if frames > limit:
        raise ValueError(f"Clip exceeds the remaining {limit} frames. Shorten it or reduce --fps")
    return w, h, frames, fps if frames > 1 else 0


def convert(path, dst, fps):
    ext = path.suffix.lower()
    if ext not in PICTURES and ext not in CLIPS:
        raise ValueError(f"Unsupported media extension {ext!r}")
    limit = 64 << 20 if ext in PICTURES else 512 << 20
    with regular_input(path, limit) as (src, _):
        if ext in PICTURES:
            result = picture(src, dst, PICTURES[ext])
            if result:
                return result
        return clip(src, dst, CLIPS[ext], fps)


def create(destination, paths, fps=10):
    if not 1 <= len(paths) <= CAPACITY or not 1 <= fps <= 24:
        raise ValueError("Choose 1 to 32 files and 1 to 24 frames per second")
    if os.path.lexists(destination):
        raise FileExistsError(f"Choose a new library path. Keeping {destination}")
    names = set()
    for path in paths:
        check_name(path.name, names)
    header = bytearray(DATA)
    struct.pack_into("<8sI", header, 0, MAGIC, len(paths))
    with TemporaryDirectory(dir=destination.parent) as folder:
        pending = Path(folder) / "pending.disk"
        with pending.open("xb") as dst:
            if os.name == "posix":
                os.fchmod(dst.fileno(), 0o600)
            dst.write(header)
            for i, path in enumerate(paths):
                start = dst.tell()
                try:
                    fields = convert(path, dst, fps)
                except (ValueError, OSError) as exc:
                    raise ValueError(f"{path.name}: {exc}") from exc
                ENTRY.pack_into(header, SECTOR + i * ENTRY.size, path.name.encode("ascii"),
                                *fields, start, dst.tell() - start)
            dst.write(bytes(-dst.tell() % SECTOR))
            dst.seek(0)
            dst.write(header)
            dst.flush()
            os.fsync(dst.fileno())
        items = validate(pending)
        # Publish a complete library without ever replacing another file.
        if os.name == "nt":
            os.rename(pending, destination)
        else:
            os.link(pending, destination)
        return items


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    build = commands.add_parser("create", help="write a new library")
    build.add_argument("library", type=Path)
    build.add_argument("files", type=Path, nargs="+")
    build.add_argument("--fps", type=int, default=10, help="clip frame rate, 1 to 24 (default 10)")
    commands.add_parser("list", help="check library and list contents").add_argument("library", type=Path)
    args = parser.parse_args()
    try:
        items = (create(args.library, args.files, args.fps) if args.command == "create"
                 else validate(args.library))
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
    for name, w, h, frames, fps in items:
        duration = f"{frames / fps:.1f}s at {fps} fps" if fps else "picture"
        print(f"{w}x{h}   {duration}   {name}")


if __name__ == "__main__":
    main()
