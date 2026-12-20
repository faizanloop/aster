#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Inspect and export Home snapshots, or make a new disk from source files.

Run after shutting down the guest. This tool never edits an existing image.
"""
import argparse
import hashlib
import os
import tempfile
import re
import struct
from dataclasses import dataclass
from pathlib import Path

SECTOR = 512
V1 = 1024 * 1024
V2 = 8 * V1
LIMIT = 32768
CAPACITY = 64
INDEX = struct.Struct("<24sII32s")
HEADER = struct.Struct("<8sQII2B454x32s")
TAIL = bytes.fromhex("1a9c83d5344219f2b94d67153bcf5ad9")


def label(version):
    return f"ASTER12-STORE-V{version}".encode("ascii") + TAIL


def data_offset(i, slot):
    return 64 * SECTOR + (2 * i + slot) * LIMIT


def sha(data):
    return hashlib.sha256(data).digest()


def valid(name, data, limit):
    if not re.fullmatch(r"[a-zA-Z0-9_-][a-zA-Z0-9_.-]{0,22}", name):
        raise ValueError(f"unsupported Aster file name {name!r}")
    if len(data) >= limit:
        raise ValueError(f"{name} exceeds {limit - 1} bytes")
    if any(c != 10 and not 32 <= c <= 126 for c in data):
        raise ValueError(f"{name} requires printable ASCII with LF line endings")


@dataclass
class Snapshot:
    version: int
    generation: int
    scene: int
    dark: int
    files: dict
    bank: int = -1


def snapshot(raw, version, bank):
    start = ((8 + 16 * bank) if version == 2 else (1 + 160 * bank)) * SECTOR
    h = raw[start:start + SECTOR]
    if not any(h):
        return None
    tag, generation, value, count, scene, dark, digest = HEADER.unpack(h)
    if tag != f"ASTERFS{version}".encode("ascii") or not generation:
        raise ValueError("invalid bank header")
    offset = start + SECTOR
    files = {}
    if version == 1:
        if count != 66560:
            raise ValueError("wrong v1 payload size")
        old = raw[offset:offset + count]
        fnv = 2166136261
        for c in h[8:16] + old:
            fnv = ((fnv ^ c) * 16777619) & 0xffffffff
        if value != fnv:
            raise ValueError("v1 payload checksum mismatch")
        scene, dark = old[-512:-510]
        for i in range(16):
            name, size = struct.unpack_from("<24sI", old, i * 4128)
            if not name[0]:
                continue
            if size > 4095 or 0 not in name or old[i * 4128 + 32 + size]:
                raise ValueError("invalid v1 record")
            name = name.split(b"\0")[0].decode("ascii")
            body = old[i * 4128 + 32:i * 4128 + 32 + size]
            valid(name, body, 4096)
            if name in files:
                raise ValueError("duplicate file")
            files[name] = body
    else:
        if value != CAPACITY * INDEX.size or count != CAPACITY:
            raise ValueError("wrong v2 index size")
        index = raw[offset:offset + value]
        if digest != sha(h[:480] + index):
            raise ValueError("index checksum mismatch")
        for i, (name, size, slot, checksum) in enumerate(INDEX.iter_unpack(index)):
            if not name[0] and size == slot == 0:
                continue
            if not name[0] or 0 not in name or size >= LIMIT or slot > 1:
                raise ValueError("invalid v2 record")
            name = name.split(b"\0")[0].decode("ascii")
            base = data_offset(i, slot)
            body = raw[base:base + size]
            if sha(body) != checksum:
                raise ValueError(f"{name} checksum mismatch")
            valid(name, body, LIMIT)
            if name in files:
                raise ValueError("duplicate file")
            files[name] = body
    if scene > 2 or dark > 1:
        raise ValueError("invalid appearance fields")
    return Snapshot(version, generation, scene, dark, files, bank)


def inspect(raw):
    version = {V1: 1, V2: 2}.get(len(raw))
    if not version or raw[:32] != label(version):
        raise ValueError("unknown disk label or size")
    valid_banks, warnings = [], []
    for n in (0, 1):
        try:
            entry = snapshot(raw, version, n)
            if entry:
                valid_banks.append(entry)
        except ValueError as e:
            warnings.append(f"Bank {n} rejected. {e}")
    if not valid_banks:
        if warnings:
            raise ValueError("No usable snapshot. " + " ".join(warnings))
        return Snapshot(version, 0, 0, 0, {}), warnings
    return max(valid_banks, key=lambda item: item.generation), warnings


@dataclass
class Draft:
    version: int
    name: str
    position: int
    language: int
    data: bytes


def drafts(raw):
    """Decode recovery independently from saved files. No mounting or writes."""
    if len(raw)!=V2 or raw[:32]!=label(2):
        raise ValueError("draft recovery requires a v2 Home image")
    tag=b"ASTREC02".ljust(480,b"\0")
    policy=tag+sha(tag)
    if raw[8448*SECTOR:8450*SECTOR] != policy*2:
        return {}, ["Draft recovery is off or the policy was interrupted."]
    result,problems={},[]
    for i in range(4):
        for side in range(2):
            start=(8464+(2*i+side)*65)*SECTOR
            h=raw[start:start+SECTOR]
            if not any(h):
                continue
            try:
                magic,ver,slot,n,pos,mode,name=struct.unpack_from("<8sQIIIi24s",h)
                if magic!=b"ASTDRF02" or slot!=i or not ver or n>=LIMIT or pos>n:
                    raise ValueError("invalid record")
                data=raw[start+SECTOR:start+SECTOR+n]
                if sha(h[:480]+data)!=h[480:] or 0 not in name:
                    raise ValueError("checksum or name mismatch")
                name=name.split(b"\0")[0].decode("ascii")
                valid(name or "Untitled",data,LIMIT)
                if i not in result or result[i].version<ver:
                    result[i]=Draft(ver,name,pos,mode,data)
            except ValueError as exc:
                problems.append(f"Draft {i+1} copy {side} rejected. {exc}")
    return result,problems


def build(files, scene=0, dark=0):
    if len(files) > CAPACITY or scene not in (0, 1, 2) or dark not in (0, 1):
        raise ValueError("invalid file count or appearance settings")
    raw = bytearray(V2)
    raw[:32] = label(2)
    if not files and not scene and not dark:
        return raw
    index = bytearray(INDEX.size * CAPACITY)
    for i, (name, data) in enumerate(files.items()):
        valid(name, data, LIMIT)
        INDEX.pack_into(index, i * INDEX.size, name.encode("ascii"), len(data), 1, sha(data))
        pos = data_offset(i, 1)
        raw[pos:pos + len(data)] = data
    h = HEADER.pack(b"ASTERFS2", 1, len(index), CAPACITY, scene, dark, bytes(32))
    start = 24 * SECTOR
    raw[start:start + SECTOR + len(index)] = h[:480] + sha(h[:480] + index) + index
    return raw


def load(path):
    if not path.is_file() or path.is_symlink() or path.stat().st_size not in (V1, V2):
        raise ValueError("expected a regular 1 MiB or 8 MiB image")
    view, warnings = inspect(path.read_bytes())
    for msg in warnings:
        print(msg)
    return view


def history(path):
    """Read both banks from one offline snapshot, newest first."""
    if path.is_symlink() or not path.is_file() or path.stat().st_size not in (V1, V2):
        raise ValueError("expected a regular 1 MiB or 8 MiB image")
    raw = path.read_bytes()
    newest, warnings = inspect(raw)
    for message in warnings:
        print(message)
    valid_banks = []
    for bank in (0, 1):
        try:
            item = snapshot(raw, newest.version, bank)
        except ValueError:
            continue  # inspect already reported this bank
        if item:
            valid_banks.append(item)
    return sorted(valid_banks, key=lambda item: item.generation, reverse=True)


def restore_generation(source, generation, destination):
    """Rebuild saved documents into a new v2 disk, preserving the input."""
    matches = [item for item in history(source) if item.generation == generation]
    if len(matches) != 1:
        raise ValueError("expected exactly one valid snapshot for the requested generation")
    selected = matches[0]
    payload = build(selected.files, selected.scene, selected.dark)
    with tempfile.TemporaryDirectory(dir=destination.parent) as tmp:
        temp = Path(tmp) / "snapshot.disk"
        with temp.open("xb") as out:
            out.write(payload)
            out.flush()
            os.fsync(out.fileno())
        restored, warnings = inspect(temp.read_bytes())
        if warnings or (restored.files, restored.scene, restored.dark) != (
                selected.files, selected.scene, selected.dark):
            raise ValueError("restored snapshot did not verify")
        if os.name == "nt":
            os.rename(temp, destination)
        else:
            os.link(temp, destination)
    return len(selected.files)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    actions = ap.add_subparsers(dest="action", required=True)
    create = actions.add_parser("create", help="create a new v2 image, optionally adding text files")
    create.add_argument("image", type=Path)
    create.add_argument("files", type=Path, nargs="*")
    create.add_argument("--from-disk", type=Path, help="copy the newest valid snapshot of another image")
    ls = actions.add_parser("list", help="check both banks and list the newest valid snapshot")
    ls.add_argument("image", type=Path)
    export = actions.add_parser("extract", help="copy files to a new directory")
    export.add_argument("image", type=Path)
    export.add_argument("folder", type=Path)
    recovery = actions.add_parser("recover", help="extract valid opted-in draft copies separately")
    recovery.add_argument("image", type=Path)
    recovery.add_argument("folder", type=Path)
    versions = actions.add_parser("history", help="compare retained saved generations offline")
    versions.add_argument("image", type=Path)
    restore = actions.add_parser("restore", help="restore saved documents and appearance to a new v2 image")
    restore.add_argument("image", type=Path)
    restore.add_argument("generation", type=int)
    restore.add_argument("destination", type=Path)
    opts = ap.parse_args()
    if opts.action == "history":
        entries = history(opts.image)
        if not entries:
            print("No saved generations")
        for item in entries:
            print(f"Bank {item.bank}   generation {item.generation}   {len(item.files)} documents")
        if len(entries) == 2:
            current, older = entries
            print(f"Changes from generation {older.generation} to {current.generation}")
            for name in sorted(current.files.keys() | older.files.keys()):
                if current.files.get(name) != older.files.get(name):
                    status = ("added" if name not in older.files else
                              "deleted" if name not in current.files else "modified")
                    print(status, name)
        return
    if opts.action == "restore":
        count = restore_generation(opts.image, opts.generation, opts.destination)
        print(f"Verified {count} saved documents in new Home v2 disk. Drafts excluded.")
        return
    if opts.action=="recover":
        if (not opts.image.is_file() or opts.image.is_symlink() or opts.image.stat().st_size!=V2):
            raise ValueError("expected a regular 8 MiB image")
        copies, warnings=drafts(opts.image.read_bytes())
        for warning in warnings:
            print(warning)
        if not copies:
            print("No recovery copies available")
            return
        opts.folder.mkdir()
        for index,record in copies.items():
            name=f"Draft-{index+1}-"+(record.name or "Untitled.txt")
            with (opts.folder/name).open("xb") as dest:
                dest.write(record.data)
            print(name,len(record.data),"bytes")
        return
    if opts.action == "create":
        base = load(opts.from_disk) if opts.from_disk else Snapshot(2, 0, 0, 0, {})
        for path in opts.files:
            if not path.is_file() or path.is_symlink() or path.stat().st_size > LIMIT * 2:
                raise ValueError(f"expected a small regular file at {path}")
            if path.name in base.files:
                raise ValueError(f"duplicate name {path.name}")
            base.files[path.name] = path.read_bytes().replace(b"\r\n", b"\n").replace(b"\t", b"    ")
        payload = build(base.files, base.scene, base.dark)
        with opts.image.open("xb") as out:
            out.write(payload)
    view = load(opts.image)
    print(f"Home v{view.version}   generation {view.generation}   {len(view.files)} files")
    if opts.action == "extract":
        opts.folder.mkdir()
    for filename, data in view.files.items():
        if opts.action == "extract":
            with (opts.folder / filename).open("xb") as dest:
                dest.write(data)
        print(f"{len(data):5}   {filename}")


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, struct.error) as exc:
        raise SystemExit(str(exc)) from exc
