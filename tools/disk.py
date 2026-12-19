# SPDX-License-Identifier: GPL-2.0-only
"""A small, deterministic ISO 9660 and El Torito writer for the Aster live CD."""

import argparse
import hashlib
import home
import struct
from pathlib import Path

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--build-dir", type=Path, default=root / "build")
parser.add_argument("--out", type=Path, default=root / "media")
parser.add_argument("--chunks", action="store_true")
parser.add_argument("--pack-chunks", action="store_true")
options = parser.parse_args()
out = options.out
out.mkdir(exist_ok=True, parents=True)
build = options.build_dir
kernel = (build / "kernel.bin").read_bytes()
chunks = (len(kernel) + 32767) // 32768
if not 1 <= chunks <= 16:
    raise SystemExit("The real-mode load area is limited to 512 KiB.")
if options.chunks:
    print(chunks)
    raise SystemExit()
volume = (build / "Apps.pack").read_bytes()
volume_blocks = (len(volume) + 32767) // 32768
if not 1 <= volume_blocks <= 16384:
    raise SystemExit("Application volume must be in the range 1 byte to 512 MiB.")
if options.pack_chunks:
    print(volume_blocks)
    raise SystemExit()
B = 2048
boot = (build / "boot.bin").read_bytes()
assert len(boot) == B
pack_lba = 25 + chunks * 16
size = pack_lba + volume_blocks * 16
disc = bytearray(B * size)


def put(block, offset, payload):
    i = block * B + offset
    disc[i : i + len(payload)] = payload


def le16(n):
    return struct.pack("<H", n)


def le32(n):
    return struct.pack("<I", n)


def dual16(n):
    return le16(n) + struct.pack(">H", n)


def dual32(n):
    return le32(n) + struct.pack(">I", n)


def record(lba, length, name, directory=False):
    length_byte = 33 + len(name) + (len(name) % 2 == 0)
    r = bytes([length_byte, 0]) + dual32(lba) + dual32(length)
    r += bytes([126, 1, 1, 0, 0, 0, 0, 2 if directory else 0, 0, 0])
    r += dual16(1) + bytes([len(name)]) + name
    return r.ljust(length_byte, b"\0")


put(16, 0, b"\1CD001\1\0" + b"ASTER".ljust(32) + b"ASTER_12".ljust(32))
put(16, 80, dual32(size))
put(16, 120, dual16(1) * 2 + dual16(B) + dual32(10))
put(16, 140, le32(19))
put(16, 148, struct.pack(">I", 20))
put(16, 156, record(21, B, b"\0", True))
put(16, 190, b" " * 623)
put(16, 813, (b"2026010100000000\0") * 2 + (b"0000000000000000\0") * 2 + b"\1")
put(17, 0, b"\0CD001\1EL TORITO SPECIFICATION")
put(17, 71, le32(22))
put(18, 0, b"\xffCD001\1")
for block, order in [(19, "<"), (20, ">")]:
    put(block, 0, b"\1\0" + struct.pack(order + "IH", 21, 1) + b"\0\0")
put(
    21,
    0,
    record(21, B, b"\0", True)
    + record(21, B, b"\1", True)
    + record(22, B, b"BOOT.CAT;1")
    + record(24, B, b"BOOT.BIN;1")
    + record(25, len(kernel), b"KERNEL.BIN;1")
    + record(pack_lba, len(volume), b"APPS.PAK;1"),
)
verify = b"\1\0\0\0" + b"Aster 12".ljust(24) + b"\0\0\x55\xaa"
put(22, 0, verify)
put(22, 28, le16(-sum(struct.unpack("<16H", verify)) & 0xFFFF))
put(22, 32, b"\x88\0\0\0\0\0" + le16(4) + le32(24))
put(24, 0, boot)
put(25, 0, kernel)
put(pack_lba, 0, volume)
iso = out / "Aster12.iso"
for target in (iso, out / "Blank.disk", out / "Workspace.disk"):
    if target.is_symlink() or (target.exists() and not target.is_file()):
        raise SystemExit("Refusing to replace a non-regular image file")
iso.write_bytes(disc)
# The launcher always copies this empty template to a new file on first use.
signature = b"ASTER12-STORE-V1" + bytes.fromhex("1a9c83d5344219f2b94d67153bcf5ad9")
(out / "Blank.disk").write_bytes(signature.ljust(1024 * 1024, b"\0"))
(out / "Workspace.disk").write_bytes(home.build({}))
print(f"{iso.name}  {len(disc)} bytes, kernel {len(kernel)} bytes")
print("SHA256", hashlib.sha256(disc).hexdigest())
