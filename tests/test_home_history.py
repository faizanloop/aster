# SPDX-License-Identifier: GPL-2.0-only
import contextlib
import io
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"))
import home


class History(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.source = Path(tmp.name)/"Home.disk"
        self.dest = self.source.with_name("new.disk")
        raw = home.build({"note.txt": b"previous"}, scene=2, dark=1)
        # A second valid generation deletes the document and changes appearance.
        index = bytes(home.CAPACITY * home.INDEX.size)
        header = home.HEADER.pack(b"ASTERFS2", 2, len(index), home.CAPACITY, 1, 0, bytes(32))
        start = 8*home.SECTOR
        raw[start:start+home.SECTOR+len(index)] = header[:480]+home.sha(header[:480]+index)+index
        self.source.write_bytes(raw)
        self.raw = raw

    def test_recover_deleted_document(self):
        self.assertEqual([s.generation for s in home.history(self.source)], [2,1])
        self.assertEqual(home.restore_generation(self.source, 1, self.dest), 1)
        saved = home.load(self.dest)
        self.assertEqual((saved.files,saved.scene,saved.dark), ({"note.txt":b"previous"},2,1))
        self.assertEqual(self.source.read_bytes(), self.raw)

    def test_refuse_overwrite_and_unknown_generation(self):
        with self.assertRaises(ValueError):
            home.restore_generation(self.source, 3, self.dest)
        self.assertFalse(self.dest.exists())
        for target in (self.source, self.dest):
            if target == self.dest:
                target.write_bytes(b"keep")
            with self.assertRaises(FileExistsError):
                home.restore_generation(self.source, 1, target)
        self.assertEqual(self.source.read_bytes(), self.raw)
        self.assertEqual(self.dest.read_bytes(), b"keep")

    def test_reject_corrupt_bank(self):
        self.raw[home.data_offset(0,1)] ^= 1
        self.source.write_bytes(self.raw)
        with contextlib.redirect_stdout(io.StringIO()), self.assertRaises(ValueError):
            home.restore_generation(self.source, 1, self.dest)
        self.assertFalse(self.dest.exists())
