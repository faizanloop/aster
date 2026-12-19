# SPDX-License-Identifier: GPL-2.0-only
"""Compare the kernel's next-fit scan to a simple reference implementation."""
import os
from pathlib import Path
import shlex
import subprocess
from tempfile import TemporaryDirectory
import unittest


class FrameScanTests(unittest.TestCase):
    def test_frame_scan_matches_reference(self):
        source = Path(__file__).with_name("frame_scan.c").resolve()
        with TemporaryDirectory() as folder:
            binary = Path(folder) / "frame-scan"
            cc = shlex.split(os.environ.get("CC", "gcc"))
            subprocess.run(
                [*cc, "-O2", "-std=c11", "-Wall", "-Wextra", "-Werror",
                 str(source), "-o", str(binary)], check=True, timeout=30
            )
            subprocess.run([str(binary)], check=True, timeout=10)


if __name__ == "__main__":
    unittest.main()
