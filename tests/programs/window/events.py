# SPDX-License-Identifier: GPL-2.0-only
"""Treat the surface as an ordinary descriptor, including split records."""
import fcntl
import os
import select
import struct

if 'aster' not in os.listdir('/dev'):
    try:
        os.open('/dev/aster', os.O_RDWR)
    except FileNotFoundError:
        print("window unavailable")
    else:
        raise AssertionError("a window handle was granted")
    raise SystemExit(0)

fd = os.open('/dev/aster', os.O_RDWR | os.O_NONBLOCK)
assert select.select([fd], [fd], [], 0) == ([], [fd], [])
try:
    os.read(fd, 20)
    raise AssertionError("read without input")
except BlockingIOError:
    pass
fcntl.fcntl(fd, fcntl.F_SETFL, os.O_RDWR)
assert os.read(fd, 20) == bytes(20)
frame = b'\x90\xb9\x71\x00' * (480 * 272)
assert os.writev(fd, [frame[:3], frame[3:]]) == len(frame)
frame = b'\xcc\x60\x35\x00' * (480 * 272)
for i in range(8):
    assert os.write(fd, frame) == len(frame)
assert select.select([fd], [], [])[0] == [fd]
a, b = bytearray(7), bytearray(13)
assert os.readv(fd, [a, b]) == 20
kind, key, mods, x, y = struct.unpack('<5i', a+b)
assert kind == 2
print('clicked', x, y)
os.close(fd)
