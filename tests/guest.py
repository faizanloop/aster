# SPDX-License-Identifier: GPL-2.0-only
"""QMP helpers for testing unmodified release images through PS/2 and VGA."""
from pathlib import Path
import os
import struct
import time
import zlib
from smoke import FONT, VM, check

OUTPUT = 0xDCE7F9
INK = 0x12213A
MONO = 6


def disk_args(path, name, readonly):
    spec = "if=none,id=" + name + ",format=raw,file=" + str(path).replace(",", ",,")
    return ["-drive", spec + (",readonly=on" if readonly else ""),
            "-device", "virtio-blk-pci,disable-modern=on,drive=" + name]


def firmware(ovmf):
    return ovmf / "OVMF_CODE_4M.fd", ovmf / "OVMF_VARS_4M.fd"


def png(width, height, rgb):
    def chunk(name, data):
        return (struct.pack(">I", len(data)) + name + data
                + struct.pack(">I", zlib.crc32(name + data)))
    stride = width * 3
    scan = b"".join(b"\x00" + rgb[y:y + stride] for y in range(0, len(rgb), stride))
    return (b"\x89PNG\r\n\x1a\n"
            + chunk(b"IHDR", struct.pack(">2I5B", width, height, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(scan, 9)) + chunk(b"IEND", b""))


class Guest(VM):
    """No guest additions or serial input. A submitted program must finish in
    the expected state and render the expected pixels on the real desktop."""
    def __init__(self, qemu, work, name, *, tools=None, home=None, rng=True,
                 cpu=None, extra=(), **kwargs):
        args = list(extra)
        if cpu:
            args += ["-cpu", cpu]
        if rng:
            args += ["-device", "virtio-rng-pci,disable-modern=on"]
        if tools:
            args += disk_args(tools, "tools", True)
        if home:
            args += disk_args(home, "home", False)
        super().__init__(qemu, work, name, extra=args, **kwargs)
        self.name = name
        self.mouse(1170, 585)  # Do not obscure terminal glyphs with the cursor.
        print(f"BOOT  {name}   {self.w if hasattr(self, 'w') else ''} {self.boot_seconds:.2f} s", flush=True)

    def type_text(self, s):
        table = dict(zip(" \n-=[]\\;',./`", ("spc ret minus equal bracket_left bracket_right "
                          "backslash semicolon apostrophe comma dot slash grave_accent").split()))
        upper = dict(zip('!@#$%^&*()_+{}|:"<>?~', '1234567890-=[]\\;\',./`'))
        delay = float(os.environ.get("ASTER_KEY_DELAY", "0.042"))
        for c in s:
            key = upper.get(c, c.lower())
            self.hmp("sendkey " + ("shift-" if c != key else "") + table.get(key, key) + " 14")
            time.sleep(delay)
        time.sleep(0.12)

    def line(self, text):
        self.type_text(text)
        self.key("ret", 0.16)

    def save(self, name):
        self.shot(name)
        (self.dir / (name + ".png")).write_bytes(png(self.w, self.h, self.data))
        (self.dir / (name + ".ppm")).unlink()

    def text_on_screen(self, s, color=OUTPUT, font=MONO):
        # Find a color transition with the same bitmap font as the guest.
        # Flat areas in that color do not count as a text match.
        col = 0
        for ch in s:
            off, x, y, w, h = struct.unpack_from("<Ibbbb", FONT, (font * 95 + ord(ch) - 32) * 8)
            for i in range(w * h):
                a = FONT[off + 1 + i // 2]
                if (a & 15 if i % 2 else a >> 4) != 15:
                    continue
                dim = None
                for j in range(w*h):
                    pair = FONT[off + 1 + j//2]
                    if (pair & 15 if j%2 else pair >> 4) < 6:
                        dim = ((j//w - i//w)*self.w + j%w - i%w)*3
                        break
                marker = color.to_bytes(3, "big")
                pos = self.data.find(marker)
                while pos != -1:
                    if not pos % 3 and (dim is None or self.data[pos+dim:pos+dim+3] != marker):
                        top, left = divmod(pos // 3, self.w)
                        left -= x + col + i % w
                        top -= y + i // w
                        if left >= 0 and top >= 0 and self.has_text(left, top, s, font, color):
                            return True
                    pos = self.data.find(marker, pos + 1)
                return False
            col += FONT[off]
        return False

    def expect(self, name, text, *, timeout=3, color=OUTPUT, font=MONO):
        end = time.monotonic() + timeout
        while True:
            self.shot(name)
            if self.text_on_screen(text, color, font):
                break
            if time.monotonic() >= end:
                self.save(name)
                raise AssertionError(f"{name} missing VGA text {text!r}. See {self.dir}")
            time.sleep(0.15)
        (self.dir / (name + ".png")).write_bytes(png(self.w, self.h, self.data))
        (self.dir / (name + ".ppm")).unlink()
        check(True, f"{name} rendered {text!r}")

    def run(self, code, expected, name, status=0, timeout=140):
        before = self.log.read_text().count("script: exit status ")
        self.line(code)
        start = time.monotonic()
        self.done(before, status, timeout)
        print(f"JOB   {name}   {time.monotonic()-start:.3f} s", flush=True)
        if expected:
            self.expect(name, expected)

    def done(self, before, status=0, timeout=60):
        log = self.wait_for("script: exit status ", before+1, timeout)
        if f"script: exit status {status}" not in log[log.rfind("script: exit status "):]:
            self.save(self.name + "-unexpected")
            raise AssertionError(log[-800:])
        time.sleep(0.22)

    def poweroff(self):
        self.key("f12")
        self.key("s")
        self.p.wait(12)
        check(self.p.returncode == 0, "Guest powered off cleanly")
