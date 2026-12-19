# SPDX-License-Identifier: GPL-2.0-only
"""Validate the native appearance commands and nominal contrast colors."""
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import unittest

ROOT = Path(__file__).resolve().parents[1]
HARNESS = r'''
#include "user/appearance.h"
extern int printf(const char *, ...);

static int command(int k, int mods, int bg, int high, int action, int arg) {
    AppearanceCommand got = appearance_shortcut(k, mods, bg, high);
    return got.action == action && got.arg == arg;
}
int main(void) {
    if (!command('C', SHIFT, 1, 0, CONTRAST, 1) ||
        !command('c', 0, 1, 1, CONTRAST, 0) ||
        !command('c', CONTROL, 1, 0, NONE, 0) ||
        !command('c', ALT, 1, 0, NONE, 0) ||
        !command('0', 0, 1, 1, PALETTE, -1) ||
        !command('d', 0, 1, 0, LIGHTDARK, 1) ||
        !command(K_LEFT, 0, 0, 0, PALETTE, 2) ||
        !command(K_RIGHT, 0, 2, 1, PALETTE, 0))
        return 1;
    for (int dark = 0; dark < 2; dark++) {
        const Theme *t = &appearance_colors[1][dark];
        printf("%x %x %x %x %x %x %x %x\n", t->bg, t->card, t->ink, t->muted,
               t->border, t->hover, t->accent, t->gentle);
    }
    return 0;
}
'''


def luminance(rgb):
    def linear(value):
        s = value / 255
        return s / 12.92 if s <= 0.04045 else ((s + 0.055) / 1.055) ** 2.4

    return sum(linear(rgb >> shift & 255) * weight
               for shift, weight in ((16, 0.2126), (8, 0.7152), (0, 0.0722)))


def ratio(a, b):
    low, high = sorted((luminance(a), luminance(b)))
    return (high + 0.05) / (low + 0.05)


class NativeAppearance(unittest.TestCase):
    def test_shortcuts_and_text_colors(self):
        with TemporaryDirectory() as tmp:
            src = Path(tmp) / "appearance.c"
            src.write_text(HARNESS)
            binary = src.with_suffix("")
            subprocess.run(
                [os.environ.get("CC", "cc"), "-std=gnu11", "-ffreestanding",
                 "-I", str(ROOT), "-I", str(ROOT / "include"),
                 str(src), "-o", str(binary)], check=True)
            lines = subprocess.check_output([binary], text=True).splitlines()
        self.assertEqual(len(lines), 2)
        for dark, line in enumerate(lines):
            bg, card, ink, muted, border, hover, accent, gentle = (
                int(value, 16) for value in line.split())
            for base in (bg, card, hover, gentle):
                self.assertGreater(ratio(ink, base), 7)
                self.assertGreater(ratio(muted, base), 4.5)
            self.assertGreater(ratio(border, bg), 3)
            self.assertGreater(ratio(accent, bg), 4.5)
            self.assertGreater(ratio(0x112721 if dark else 0xFFFFFF, accent), 4.5)


if __name__ == "__main__":
    unittest.main()
