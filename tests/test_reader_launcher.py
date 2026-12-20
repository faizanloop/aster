# SPDX-License-Identifier: GPL-2.0-only
"""Check network opt-in, option conflicts and disk roles without launching a VM."""
import contextlib
import io
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import run
import web_media
from reader_lab import qemu_flags


class ReaderLauncher(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)
        (self.folder / "Aster12.iso").touch()
        self.url = "https://example.com/"

    def invoke(self, *options, status=0):
        argv = ["run.py", "--qemu", "qemu", "--live", "--lite", "--media", str(self.folder), *options]
        with patch.object(sys, "argv", argv), patch("run.subprocess.call", return_value=0) as start, \
                contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()) as errors:
            result = run.main()
            self.assertEqual(result, status, errors.getvalue())
            if status:
                start.assert_not_called()
                return
            return start.call_args.args[0]

    def test_offline_default_and_explicit_web(self):
        with patch("run.fixture") as service:
            command = self.invoke()
            self.assertIn("none", command)
            self.assertNotIn("-netdev", command)
            service.assert_not_called()
            service.return_value.__enter__.return_value = qemu_flags(12345, "reconnect=1")
            command = self.invoke("--web-page", self.url)
            service.assert_called_once_with("qemu", web_pages=[self.url])
            self.assertIn("restrict=on", command[command.index("-netdev") + 1])
            self.assertNotIn(self.url, " ".join(command))

    def test_conflicting_options(self):
        for options in [("--web-page", self.url, "--reader-lab"),
                        ("--web-media", self.url, "--library", "photo.disk"),
                        ("--programs", "apps.disk", "--no-programs")]:
            with self.subTest(options=options), self.assertRaises(SystemExit) as error:
                self.invoke(*options)
            self.assertEqual(error.exception.code, 2)

    def test_invalid_page_prevents_media_download(self):
        with patch.object(web_media, "prepare") as prepare:
            self.invoke("--web-page", "http://example.com", "--web-media", self.url, status=1)
            prepare.assert_not_called()

    def test_library_and_programs_are_read_only(self):
        programs = self.folder / "signed.disk"
        programs.write_bytes(b"ASTAPP01".ljust(512, b"\0"))
        photo = self.folder / "one.png"
        from PIL import Image
        Image.new("RGB", (2, 2), "red").save(photo)
        library = self.folder / "clips,1.disk"
        run.media_library.create(library, [photo])
        command = self.invoke("--programs", str(programs), "--library", str(library))
        drives = [value for value in command if value.startswith("if=none,")]
        self.assertEqual(len(drives), 2)
        self.assertTrue(all("readonly=on" in drive for drive in drives))
        self.assertIn("clips,,1.disk", " ".join(drives))
        self.invoke("--programs", str(library), status=1)
        self.invoke("--library", str(programs), status=1)
        self.invoke("--programs", str(self.folder / "missing.disk"), status=1)

    def test_web_media_alone_preserves_network_isolation(self):
        def prepare(urls, folder):
            self.assertEqual(urls, [self.url])
            photo = folder / "one.png"
            from PIL import Image
            Image.new("RGB", (2, 2), "green").save(photo)
            path = folder / "Web.disk"
            run.media_library.create(path, [photo])
            return path
        with patch.object(web_media, "prepare", side_effect=prepare) as download:
            command = self.invoke("--web-media", self.url)
            self.assertNotIn("-netdev", command)
            self.assertIn("Web.disk,readonly=on", " ".join(command))
            self.assertFalse(download.call_args.args[1].exists())


if __name__ == "__main__":
    unittest.main()
