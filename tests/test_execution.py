# SPDX-License-Identifier: GPL-2.0-only
"""Run Aster's ELF loader, mapping policy and stop reporting on a host frame pool."""
import os
from pathlib import Path
import shlex
import subprocess
from tempfile import TemporaryDirectory
import unittest


ROOT = Path(__file__).resolve().parents[1]


class ExecutionTests(unittest.TestCase):
    def test_guest_memory_and_stop_reporting(self):
        with TemporaryDirectory() as folder:
            binary = Path(folder) / "execution"
            cc = shlex.split(os.environ.get("CC", "gcc"))
            subprocess.run(
                [*cc, "-O2", "-std=gnu11", "-Wall", "-Wextra", "-Werror",
                 "-ffreestanding", "-fno-strict-aliasing", "-ffunction-sections",
                 "-fdata-sections", "-Wl,--gc-sections", "-Iinclude",
                 "tests/execution.c", "include/common.c", "-o", str(binary)],
                cwd=ROOT, check=True, timeout=30,
            )
            subprocess.run([str(binary)], check=True, timeout=10)


if __name__ == "__main__":
    unittest.main()
