# SPDX-License-Identifier: GPL-2.0-only
"""Check the C utility logic on the host; guest tests cover the Aster ABI."""
from pathlib import Path
import os
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
STUB = r"""
#include <inttypes.h>
#include <stdio.h>
#include "aster.h"
static const char *args;
const char *aster_args(void) { return args; }
void aster_text(const char *s) { fputs(s,stdout); }
void aster_uint(uint64_t n) { printf("%" PRIu64,n); }
int main(int argc, char **argv) { args=argc>1?argv[1]:""; return app_main(); }
"""


class Workshop(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.tmp.cleanup)
        stub = Path(cls.tmp.name) / "stub.c"
        stub.write_text(STUB)
        cls.exe = Path(cls.tmp.name) / "workshop"
        subprocess.run([os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
                        "-I" + str(ROOT/"sdk"), "-I" + str(ROOT/"include"),
                        str(stub), str(ROOT/"sdk/workshop.c"), "-o", str(cls.exe)], check=True)

    def case(self, arg, expected, status=0):
        r = subprocess.run([self.exe, arg], capture_output=True, text=True, check=False)
        self.assertEqual(r.returncode, status)
        self.assertIn(expected, r.stdout)

    def test_fractional_mean(self):
        self.case("stats 2 3", "mean 2 + 1/2")

    def test_zero_and_full_width_base(self):
        self.case("base 0", "hex 0  binary 0")
        self.case("base 18446744073709551615", "hex FFFFFFFFFFFFFFFF  binary " + "1" * 64)

    def test_overflow_and_trailing_junk(self):
        self.case("stats 18446744073709551615 1", "representable sum", 2)
        self.case("base 18446744073709551616", "64-bit integer", 2)
        self.case("base 4x", "64-bit integer", 2)

    def test_word_boundaries(self):
        self.case("words two  words ", "words 2  characters 11")
        self.case("words", "words 0  characters 0")

    def test_gcd_boundaries(self):
        self.case("gcd 0 17", "gcd 17")
        self.case("gcd 0 0", "not both zero", 2)


if __name__ == "__main__":
    unittest.main()
