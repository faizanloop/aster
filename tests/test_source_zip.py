# SPDX-License-Identifier: GPL-2.0-only
"""Exercise the release preflight using small throwaway ZIP files."""
from contextlib import redirect_stdout
from io import StringIO
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest
from zipfile import ZipFile

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
from check_source_zip import REQUIRED, verify


class SourceZip(unittest.TestCase):
    def build(self, extra=(), omit=None):
        temp=TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        out=Path(temp.name)/"project.zip"
        with ZipFile(out,"w") as archive:
            for name in sorted(REQUIRED | {"examples/index.html"}):
                if name!=omit:
                    archive.writestr("Aster12/"+name,b"fixture\n")
            for name in extra:
                archive.writestr("Aster12/"+name,b"generated fixture\n")
        return out

    def test_source_archive(self):
        with redirect_stdout(StringIO()) as output:
            verify(self.build())
        self.assertIn("source files; SHA-256",output.getvalue())

    def test_generated_outputs_not_source(self):
        for name in ("media/Aster12.iso","vendor/copied.py","ports/react/live.js","Home.disk"):
            with self.subTest(name=name),self.assertRaises(ValueError):
                verify(self.build([name]))

    def test_missing_feature_matrix(self):
        with self.assertRaisesRegex(ValueError,"FEATURES.md"):
            verify(self.build(omit="FEATURES.md"))

    def test_windows_case_collision(self):
        with self.assertRaisesRegex(ValueError,"Repeated"):
            verify(self.build(["readme.md"]))


if __name__=="__main__":
    unittest.main()
