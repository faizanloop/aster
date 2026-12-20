#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Check the layout and file types of an Aster12 source ZIP, without extracting."""
import argparse
import hashlib
from pathlib import Path, PurePosixPath
import stat
import sys
from zipfile import BadZipFile, ZipFile

ROOT = "Aster12"
DIRECTORIES = {"docs", "boot", "include", "kernel", "ports", "sdk", "tests", "tools", "user", "examples", "site"}
SUFFIXES = {".S", ".c", ".h", ".cpp", ".java", ".js", ".json", ".jsx", ".mjs",
            ".ld", ".mak", ".py", ".rs", ".sh", ".ts", ".tsx", ".html", ".md", ".txt", ".cmd", ".css", ".svg"}
SPECIAL = {".github/ISSUE_TEMPLATE/boot-report.md", "LICENSE", "Makefile", ".clang-format", ".gitattributes", ".gitignore",
           "ports/PYTHON-SHA256SUMS", "ports/SHA256SUMS", "ports/TOOL-SHA256SUMS",
           "user/python/Makefile", "site/LICENSE", ".github/workflows/pages.yml",
           ".github/workflows/boot-images.yml", ".github/workflows/developer-runtime.yml"}
REQUIRED = {"README.md", "LICENSE", "FEATURES.md", "TESTED.txt", "RELEASING.md",
            "tests/web_guest.py", "kernel/main.c", "tools/workshop.sh",
            "site/index.html", ".github/workflows/pages.yml", "CODE_OF_CONDUCT.md"}
SCREENSHOTS = {"site/assets/reader.png", "site/assets/code.png",
               "site/assets/scene-0.png", "site/assets/scene-1.png", "site/assets/scene-2.png", "site/assets/scene-3.png"}
FORBIDDEN = {".git", "build", "vendor", "media", "node_modules", "__pycache__", "trust"}


def verify(path):
    if path.stat().st_size > 8 * 1024 * 1024:
        raise ValueError("Source ZIP exceeds the 8 MiB limit")
    with ZipFile(path) as archive:
        members = archive.infolist()
        if not 1 <= len(members) <= 512 or sum(m.file_size for m in members) > 8 * 1024 * 1024:
            raise ValueError("Source ZIP exceeds the member or uncompressed size limit")
        seen, files = set(), set()
        for member in members:
            raw = member.filename.rstrip("/")
            parts = raw.split("/")
            mode = stat.S_IFMT(member.external_attr >> 16)
            types = (0, stat.S_IFDIR) if member.is_dir() else (0, stat.S_IFREG)
            if (not parts or parts[0] != ROOT or "\\" in raw or ":" in raw
                    or any(not s or s in (".", "..") for s in parts)
                    or mode not in types or member.flag_bits & 1):
                raise ValueError(f"Not a safe archive member: {member.filename!r}")
            name = "/".join(parts[1:])
            lower = name.casefold()
            if lower in seen:
                raise ValueError(f"Repeated archive path: {member.filename!r}")
            seen.add(lower)
            if member.is_dir():
                if name in (".github",".github/workflows",".github/ISSUE_TEMPLATE"):
                    continue
                if len(parts)>1 and (parts[1] not in DIRECTORIES or any(
                        p.startswith(".") or p.casefold() in FORBIDDEN for p in parts[1:])):
                    raise ValueError(f"Unexpected directory: {member.filename!r}")
                continue
            if name in SCREENSHOTS:
                with archive.open(member) as image:
                    if member.file_size>512*1024 or image.read(8)!=b"\x89PNG\r\n\x1a\n":
                        raise ValueError(f"Invalid approved screenshot: {member.filename!r}")
            elif name not in SPECIAL:
                allowed_root = len(parts)==2 or parts[1] in DIRECTORIES
                if (not allowed_root or PurePosixPath(name).suffix not in SUFFIXES
                        or any(p.startswith(".") or p.casefold() in FORBIDDEN for p in parts[1:])
                        or name in ("ports/react/render.js", "ports/react/live.js")):
                    raise ValueError(f"Unexpected non-source path: {member.filename!r}")
            files.add(name)
        if REQUIRED - files:
            raise ValueError("Missing required source files: " + ", ".join(sorted(REQUIRED - files)))
        failed=archive.testzip()
        if failed is not None:
            raise ValueError(f"CRC check failed: {failed!r}")
    with path.open("rb") as handle:
        digest=hashlib.file_digest(handle,"sha256").hexdigest()
    print(f"{len(files)} source files; SHA-256 {digest}")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("zip", type=Path)
    args = p.parse_args()
    try:
        verify(args.zip)
    except (OSError, BadZipFile, ValueError) as error:
        print(f"Source ZIP check failed: {error}",file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
