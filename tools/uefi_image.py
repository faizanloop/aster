# SPDX-License-Identifier: GPL-2.0-only
"""Create a deterministic 64 MiB GPT image containing one FAT32 EFI system
partition. Write a regular file in media by default, or a new file for a signing test.
"""

import hashlib
import sys
from pathlib import Path
from struct import pack, pack_into
from uuid import UUID
from zlib import crc32

root = Path(__file__).resolve().parents[1]

if len(sys.argv) == 3:
    source, target = map(Path, sys.argv[1:])
    if target.exists() or target.is_symlink():
        raise SystemExit("Use a fresh output path")
elif len(sys.argv) == 1:
    source = root / "build" / "BOOTX64.EFI"
    target = root / "media" / "Aster12-UEFI.img"
else:
    raise SystemExit("Expected [application.efi new.img]")
app = source.read_bytes()
assert app[:2] == b"MZ"
B = 512
blocks = 131072
start = 2048
count = blocks - 4096
sectors = 993
reserved = 32
first = reserved + 2 * sectors
clusters = count - first
used = (len(app) + B - 1) // B
assert 65525 <= clusters < sectors * 128 - 2 and 0 < used <= clusters - 3
buf = bytearray(blocks * B)


def put(lba, off, d):
    pos = lba * B + off
    buf[pos : pos + len(d)] = d


# Protective MBR followed by mirrored GPT headers and partition arrays.
put(0, 446, bytes.fromhex("00000200eeffffff") + pack("<II", 1, blocks - 1))
put(0, 510, b"\x55\xaa")
guid = UUID("7a46ec91-60c6-4bb3-af2a-50ad7c4beb5e").bytes_le
esp = UUID("c12a7328-f81f-11d2-ba4b-00a0c93ec93b").bytes_le
part = UUID("3b651889-e707-46b6-934f-2ce7f353abef").bytes_le
entries = (
    esp + part + pack("<QQQ", start, start + count - 1, 0) + "Aster Live".encode("utf-16-le")
).ljust(16384, b"\0")
for here, peer, table in [(1, blocks - 1, 2), (blocks - 1, 1, blocks - 33)]:
    header = pack(
        "<8sIIIIQQQQ16sQIII",
        b"EFI PART",
        65536,
        92,
        0,
        0,
        here,
        peer,
        34,
        blocks - 34,
        guid,
        table,
        128,
        128,
        crc32(entries),
    )
    put(here, 0, header)
    put(here, 16, pack("<I", crc32(header)))
    put(table, 0, entries)

# One-sector clusters keep this compact partition above the FAT32 threshold.
label = b"ASTER LIVE "
for rel in [0, 6]:
    v = start + rel
    put(v, 0, b"\xeb\x58\x90" + b"ASTER12 ")
    put(v, 11, pack("<HBHBHHBHHHII", 512, 1, reserved, 2, 0, 0, 248, 0, 63, 255, start, count))
    put(v, 36, pack("<IHHIHH", sectors, 0, 0, 2, 1, 6))
    put(v, 64, pack("<BBBI", 128, 0, 41, 0xA5120200) + label + b"FAT32   ")
    put(v, 90, b"\xfa\xf4\xeb\xfd")
    put(v, 510, b"\x55\xaa")
    put(v + 1, 0, b"RRaA")
    put(v + 1, 484, b"rrAa" + pack("<II", clusters - 3 - used, 5 + used))
    put(v + 1, 510, b"\x55\xaa")
fat = bytearray(sectors * B)
for i, val in enumerate([0x0FFFFFF8] + [0x0FFFFFFF] * 4 + list(range(6, 5 + used)) + [0x0FFFFFFF]):
    pack_into("<I", fat, i * 4, val)
put(start + reserved, 0, fat)
put(start + reserved + sectors, 0, fat)


def entry(name, kind, num=0, size=0):
    d = bytearray(32)
    d[:11] = name.ljust(11, b" ")
    d[11] = kind
    for offset in [16, 18, 24]:
        pack_into("<H", d, offset, ((2026 - 1980) << 9) | 33)
    pack_into("<H", d, 20, num >> 16)
    pack_into("<HI", d, 26, num & 65535, size)
    return d


data = start + first
put(data, 0, entry(label, 8) + entry(b"EFI", 16, 3))
put(data + 1, 0, entry(b".", 16, 3) + entry(b"..", 16, 0) + entry(b"BOOT", 16, 4))
put(data + 2, 0, entry(b".", 16, 4) + entry(b"..", 16, 3) + entry(b"BOOTX64 EFI", 32, 5, len(app)))
put(data + 3, 0, app)
assert len(buf) == blocks * B
target.parent.mkdir(exist_ok=True)
if target.is_symlink() or (target.exists() and not target.is_file()):
    raise SystemExit("Refusing to replace a non-regular image file")
target.write_bytes(buf)
print(target.name, len(buf), "bytes, SHA256", hashlib.sha256(buf).hexdigest())
