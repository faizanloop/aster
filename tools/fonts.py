# SPDX-License-Identifier: GPL-2.0-only
"""Optional atlas rebuild. OS builds use the included 4-bit glyph data.

Pass the directories containing the OFL DM Sans and DM Mono static fonts.
Pillow is needed only when regenerating this font resource.
"""

import struct
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

sans, mono = map(Path, sys.argv[1:3])
normal = sans / "DMSans_400Regular.ttf"
bold = sans / "DMSans_700Bold.ttf"
fixed = mono / "DMMono_400Regular.ttf"
specs = [
    (normal, 13),
    (normal, 15),
    (bold, 14),
    (bold, 17),
    (bold, 22),
    (bold, 36),
    (fixed, 15),
    (fixed, 13),
]
atlas = bytearray(8 * 95 * len(specs))
for k, (font, size) in enumerate(specs):
    f = ImageFont.truetype(font, size)
    for code in range(32, 127):
        c = chr(code)
        x, y, r, b = f.getbbox(c, anchor="ls")
        w, h = r - x, b - y
        # Glyph y is relative to an optical cap-height top.
        struct.pack_into(
            "<Ibbbb", atlas, 8 * (k * 95 + code - 32), len(atlas), x, y + round(size * 0.71), w, h
        )
        advance = round(f.getlength(c))
        atlas.append(advance)
        if w * h:
            im = Image.new("L", (w, h))
            ImageDraw.Draw(im).text((-x, -y), c, fill=255, font=f, anchor="ls")
            data = list(im.getdata()) + [0]
            atlas.extend((data[n] & 240) | (data[n + 1] >> 4) for n in range(0, w * h, 2))
path = Path(__file__).resolve().parents[1] / "user" / "fonts.bin"
path.write_bytes(atlas)
print(path, len(atlas))
