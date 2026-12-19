# SPDX-License-Identifier: GPL-2.0-only
"""Run the native wallpaper renderer at boundary sizes on the host."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
PROGRAM = r"""
#include "user/ui.h"
int W, H;
Color wall[MAX_W*MAX_H];
#define CHECK(x) if (!(x)) return __LINE__
int main(void) {
    const Color sky[] = {0x233735, 0x292d35, 0x403932};
    const Color sun[] = {0xffefd0, 0xf2f6ff, 0xffebbe};
    for (int i = -1; i < 4; ++i) {
        W = 1280; H = 720;
        wall[W*H] = 0xdeadbeef;
        landscape(i);
        int k = clamp(i,0,2);
        CHECK(wall[W*H] == 0xdeadbeef);
        CHECK(wall[75*W+6] == sky[k]);
        CHECK(wall[(H*33/100)*W+W*3/4] == sun[k]);
        CHECK(wall[H*W-1] != sky[k]);
        for (int j = 0; j < W*H; ++j) CHECK(wall[j] && wall[j] <= 0xffffff);
    }
    W=1; H=1; landscape(0); CHECK(wall[0] == sky[0]);
    W=MAX_W; H=MAX_H; landscape(2); CHECK(wall[W*H-1]);
    W=0; landscape(0); CHECK(wall[0] == sky[2]);
    return 0;
}
"""

class Desktop(unittest.TestCase):
    def test_native_scenes(self):
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp)/"scene"
            subprocess.run([os.environ.get("CC","cc"), "-ffreestanding", "-Wall", "-Wextra",
                            "-Werror", "-O2", "-I.", "-Iinclude", "user/scenery.c",
                            "include/common.c", "-x", "c", "-", "-o", str(exe)],
                           cwd=ROOT, input=PROGRAM, text=True, check=True)
            self.assertEqual(subprocess.run([exe]).returncode, 0)
