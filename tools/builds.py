#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Create blank Aster Builds disks or inspect compiled guest programs offline.

The SHA-256 hashes detect damage. Local programs have no signing identity.
No executable is run by this tool. Extraction always uses a new directory.
"""
from dataclasses import dataclass
from pathlib import Path
import argparse
import hashlib
import re
import struct

SIZE=64*1024*1024
CAPACITY=15
LIMIT=4*1024*1024
LABEL=b"ASTBIN01-ASTER12-LOCAL-BUILDS-V1"
HEADER=struct.Struct("<8sQII456x32s")
RECORD=struct.Struct("<24s24sII32s40s")
KINDS={6:"TinyCC",8:"C++",9:"Rust",12:"GCC"}


@dataclass
class Program:
    name:str
    source:str
    kind:int
    size:int
    checksum:bytes
    slot:int


def create(path):
    with path.open("xb") as f:
        f.write(LABEL)
        f.truncate(SIZE)


def offset(i):
    return (i+1)*LIMIT


def text(field):
    name=field.rstrip(b"\x00")
    if len(name)>=24 or not re.fullmatch(rb"[a-zA-Z0-9_-][a-zA-Z0-9_.-]*",name):
        raise ValueError("invalid local program name")
    return name.decode("ascii")


def index(f, bank):
    f.seek((8+bank*8)*512)
    header=f.read(512)
    if not any(header):
        return None
    magic,serial,count,stride,digest=HEADER.unpack(header)
    directory=f.read(2048)
    if (magic!=b"ASTIDX01" or not serial or count!=CAPACITY or stride!=RECORD.size
        or hashlib.sha256(header[:480]+directory).digest()!=digest):
        raise ValueError("invalid directory header or checksum")
    found={}
    for i in range(CAPACITY+1):
        data=directory[i*128:(i+1)*128]
        if not any(data):
            continue
        name,source,size,kind,checksum,pad=RECORD.unpack(data)
        name,source=text(name),text(source)
        if (any(pad) or i>=CAPACITY or kind not in KINDS or not 64<=size<=LIMIT
                 or name in found or len(found)>=CAPACITY-1):
            raise ValueError("invalid local program entry")
        found[name]=Program(name,source,kind,size,checksum,i)
    return serial,found


def inspect(f):
    f.seek(0)
    if f.read(32)!=LABEL or f.seek(0,2)!=SIZE:
        raise ValueError("expected a 64 MiB Aster Builds image")
    available=[]
    warnings=[]
    for bank in range(2):
        try:
            value=index(f,bank)
        except ValueError as e:
            warnings.append(f"Bank {bank} ignored. {e}")
        else:
            if value:
                available.append(value)
    if not available and warnings:
        raise ValueError("no valid snapshot")
    serial,items=max(available,default=(0,{}),key=lambda t:t[0])
    return serial,items,warnings


def read(f,entry):
    f.seek(offset(entry.slot))
    data=f.read(entry.size)
    if hashlib.sha256(data).digest()!=entry.checksum:
        raise ValueError(f"{entry.name} failed executable checksum validation")
    return data


def main():
    p=argparse.ArgumentParser(description=__doc__)
    sub=p.add_subparsers(dest="action",required=True)
    for action in ("create","list","extract"):
        cmd=sub.add_parser(action)
        cmd.add_argument("image",type=Path)
        if action=="extract":
            cmd.add_argument("folder",type=Path)
    opt=p.parse_args()
    if opt.action=="create":
        create(opt.image)
    if not opt.image.is_file() or opt.image.is_symlink():
        raise ValueError("expected a regular file")
    with opt.image.open("rb") as f:
        serial,items,warnings=inspect(f)
        for msg in warnings:
            print(msg)
        print("Aster Builds   generation",serial,"  programs",len(items))
        if opt.action=="extract":
            opt.folder.mkdir()
        for name,entry in sorted(items.items()):
            data=read(f,entry)
            print(f"{name:23} {KINDS[entry.kind]:7} {entry.size:9}  {entry.source}")
            if opt.action=="extract":
                with (opt.folder/(name+".elf")).open("xb") as out:
                    out.write(data)


if __name__=="__main__":
    try:
        main()
    except (OSError,ValueError,struct.error) as err:
        raise SystemExit(str(err)) from err
