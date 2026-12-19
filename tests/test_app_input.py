# SPDX-License-Identifier: GPL-2.0-only
"""Fast host-side tests for the application packager's input policy."""
from pathlib import Path
import json
import os
import sys
import tempfile
import unittest
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from apps import MAX_MANIFEST, read_app, read_regular

class Sources(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.folder = Path(self.tmp.name)
        self.manifest = self.folder / "test.json"
        self.fields = dict(name="test", title="Test", summary="Packager fixture",
                           version="1", abi="native-v1", file="test.elf")
        header = bytearray(84)
        header[:7] = b"\x7fELF\x02\x01\x01"
        header[18:20] = b"\x3e\x00"
        (self.folder / "test.elf").write_bytes(header)
    def check_manifest(self, obj):
        self.manifest.write_text(json.dumps(obj), encoding="utf8")
        return read_app(self.manifest)
    def test_valid_shape(self):
        self.assertEqual(self.check_manifest(self.fields).name, "test")
    def test_non_object_root(self):
        for value in ([], None, 8, "sample"):
            with self.subTest(value=value), self.assertRaises(ValueError):
                self.check_manifest(value)
    def test_non_string_field(self):
        with self.assertRaises(ValueError):
            self.check_manifest(dict(self.fields, version=1))
    def test_subdirectory_not_sibling(self):
        with self.assertRaises(ValueError):
            self.check_manifest(dict(self.fields, file="folder/test.elf"))
    def test_manifest_size(self):
        self.manifest.write_bytes(b" " * (MAX_MANIFEST+1))
        with self.assertRaises(ValueError):
            read_app(self.manifest)
    @unittest.skipUnless(hasattr(os,"mkfifo"), "FIFO support required")
    def test_special_file(self):
        os.mkfifo(self.manifest)
        with self.assertRaises(ValueError):
            read_regular(self.manifest, 64, "manifest")
    def test_symlink(self):
        try:
            self.manifest.symlink_to(self.folder / "test.elf")
        except OSError:
            self.skipTest("symlinks unavailable")
        with self.assertRaises(ValueError):
            read_regular(self.manifest, 1024, "manifest")

if __name__ == "__main__":
    unittest.main()
