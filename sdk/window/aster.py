# SPDX-License-Identifier: GPL-2.0-only
"""Pixel graphics and focused input for Aster previews. Use preview file.py."""
from array import array
from collections import namedtuple
from functools import lru_cache
from math import isqrt
import os
import struct

WIDTH, HEIGHT = 480, 272
SMALL, BODY, BOLD, LABEL, HEADING, TITLE, MONO, CODE = range(8)
IDLE, KEY, CLICK = range(3)
LEFT, RIGHT, UP, DOWN = range(128, 132)
SHIFT, CONTROL, ALT = 1, 2, 4
Event = namedtuple('Event', 'type key modifiers x y')


@lru_cache(1)
def _font():
    with open('/lib/aster-fonts.bin', 'rb') as stream:
        return stream.read()


@lru_cache(760)
def _glyph(font, char):
    code = ord(char)
    if not 32 <= code <= 126:
        code = 63
    src = _font()
    start, dx, dy, width, height = struct.unpack_from(
        '<Ibbbb', src, ((font & 7) * 95 + code - 32) * 8)
    dots = []
    for i in range(width * height):
        pair = src[start + 1 + i // 2]
        level = (pair & 15 if i & 1 else pair >> 4) * 17
        if level:
            dots.append((dx + i % width, dy + i // width, level))
    return src[start], dots


def measure(value, font=BODY):
    """Width of a line of text in pixels."""
    return sum(_glyph(font, char)[0] for char in str(value))


class Canvas:
    width, height = WIDTH, HEIGHT

    def __init__(self):
        self.pixels = array('I', [0]) * (WIDTH * HEIGHT)
        try:
            self.fd = os.open('/dev/aster', os.O_RDWR)
        except FileNotFoundError as e:
            raise PermissionError("Use preview FILE or Ctrl+Shift+R to open a window") from e

    def fileno(self):
        """Use with select or selectors to wait without periodic idle events."""
        return self.fd

    def close(self):
        if self.fd >= 0:
            os.close(self.fd)
            self.fd = -1

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    def clear(self, color=0xffffff):
        self.pixels[:] = array('I', [color & 0xffffff]) * (WIDTH * HEIGHT)

    def rect(self, x, y, w, h, color, radius=0):
        """Fill a clipped rectangle with optional rounded corners."""
        x, y, w, h = int(x), int(y), int(w), int(h)
        a, b = max(0, x), min(WIDTH, x + w)
        if a >= b:
            return
        color &= 0xffffff
        row = array('I', [color]) * (b - a)
        r = max(0, min(int(radius), w // 2, h // 2))
        for j in range(max(0, y), min(HEIGHT, y + h)):
            d = max(0, r - (j - y + 0.5), r - (y + h - j - 0.5))
            p = j * WIDTH
            if d > 0:
                inset = r - round((r * r - d * d) ** 0.5)
                left, right = max(0, x + inset), min(WIDTH, x + w - inset)
                if right > left:
                    self.pixels[p+left:p+right] = row[:right-left]
            else:
                self.pixels[p+a:p+b] = row

    def circle(self, x, y, radius, color):
        x, y, r = int(x), int(y), int(radius)
        for j in range(max(0, y-r), min(y+r+1, HEIGHT)):
            dx = isqrt(r * r - (j - y) ** 2)
            self.rect(x - dx, j, dx * 2 + 1, 1, color)

    def text(self, x, y, value, color=0x12213a, font=BODY, max_width=WIDTH):
        x, y = int(x), int(y)
        end = min(x + max_width, WIDTH)
        color &= 0xffffff
        pixels = self.pixels
        for char in str(value):
            if x >= end:
                break
            step, dots = _glyph(font, char)
            for dx, dy, alpha in dots:
                if 0 <= x + dx < end and 0 <= y + dy < HEIGHT:
                    i = (y + dy) * WIDTH + x + dx
                    if alpha == 255:
                        pixels[i] = color
                    else:
                        f, c = 256 - alpha, pixels[i]
                        rb = ((c & 0xff00ff) * f + (color & 0xff00ff) * alpha) & 0xff00ff00
                        g = ((c & 0xff00) * f + (color & 0xff00) * alpha) & 0xff0000
                        pixels[i] = (rb | g) >> 8
            x += step
        return x

    def present(self):
        """Submit exactly one frame to the desktop."""
        buf = memoryview(self.pixels).cast('B')
        if len(buf) != 4 * WIDTH * HEIGHT:
            raise ValueError("A frame must contain 480 by 272 32-bit pixels")
        while buf:
            written = os.write(self.fd, buf)
            if written <= 0:
                raise OSError("Window closed")
            buf = buf[written:]

    def next_event(self):
        """One click or keypress, or an IDLE event after about 40 ms."""
        record = b''
        while len(record) < 20:
            data = os.read(self.fd, 20 - len(record))
            if not data:
                raise OSError("Window closed")
            record += data
        return Event(*struct.unpack('<5i', record))

    def events(self):
        while self.fd >= 0:
            yield self.next_event()
