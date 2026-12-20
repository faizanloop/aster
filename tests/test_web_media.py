# SPDX-License-Identifier: GPL-2.0-only
"""Session media checks with simulated upstream requests and real image decoding."""
from email.message import Message
from io import BytesIO
import json
import os
from pathlib import Path
import ssl
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from tools import media, web_media, web_pages

PHOTO = "https://example.com/pictures/photo.png"
CLIP = "https://example.com/movie.mp4"


class Response(BytesIO):
    def __init__(self, data, mime="image/png", status=200):
        super().__init__(data)
        self.status = status
        self.headers = Message()
        self.headers["Content-Type"] = mime


class WebMedia(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)
        image = BytesIO()
        Image.new("RGB", (8, 4), "blue").save(image, "PNG")
        self.png = image.getvalue()

    def test_verified_https_and_direct_file_only(self):
        with patch.object(web_pages.HTTPSHandler, "https_open", autospec=True,
                          return_value=Response(self.png)) as send:
            self.assertEqual(web_media.fetch(PHOTO, 512), (".png", self.png))
            handler, request = send.call_args.args
            self.assertTrue(handler._context.check_hostname)
            self.assertEqual(handler._context.verify_mode, ssl.CERT_REQUIRED)
            self.assertEqual(request.full_url, PHOTO)
            self.assertIsNone(request.get_header("Cookie"))
            self.assertIsNone(request.get_header("Authorization"))
        redirect = Response(b"", status=302)
        redirect.headers["Location"] = CLIP
        for response, message in [(redirect, "Redirect blocked"),
                                  (Response(b"<img src='/other.png'>", "text/html"), "direct"),
                                  (Response(self.png, "video/mp4"), "signature"),
                                  (Response(b"#EXTM3U", "video/webm"), "signature"),
                                  (Response(b"RIFF....WAVE", "image/webp"), "signature"),
                                  (Response(bytes(513)), "32 MiB")]:
            with self.subTest(message=message), patch.object(
                    web_pages.HTTPSHandler, "https_open", return_value=response) as send:
                with self.assertRaisesRegex(web_pages.PageError, message):
                    web_media.fetch(PHOTO, 512)
                send.assert_called_once()

    def test_validate_all_choices_before_any_download(self):
        with patch.object(web_media, "retrieve") as download:
            for urls in ([], [PHOTO, PHOTO], [PHOTO, "http://example.com/clip.mp4"],
                         [PHOTO, "https://localhost/"], [PHOTO, "https://user:password@example.com/"],
                         [f"{PHOTO}?id={i}" for i in range(9)]):
                with self.subTest(urls=urls), self.assertRaises(ValueError):
                    web_media.prepare(urls, self.folder)
            download.assert_not_called()

    def test_output_and_temporary_file_cleanup(self):
        with patch.object(web_media, "retrieve", return_value=(".png", self.png)):
            path = web_media.prepare([PHOTO], self.folder)
        self.assertEqual(media.validate(path), [("Web-1.png", 8, 4, 1, 0)])
        self.assertEqual(list(self.folder.iterdir()), [path])
        with patch.object(web_media, "retrieve") as download, self.assertRaises(FileExistsError):
            web_media.prepare([CLIP], self.folder)
        download.assert_not_called()

    def test_total_budget_and_cleanup(self):
        with patch.object(web_media, "FILE_LIMIT", 8), patch.object(web_media, "TOTAL_LIMIT", 12), \
             patch.object(web_media, "retrieve", side_effect=lambda url, size: (".png", bytes(size))) as download:
            with self.assertRaisesRegex(ValueError, "total limit"):
                web_media.prepare([PHOTO, CLIP, "https://example.com/third"], self.folder)
        self.assertEqual([call.args for call in download.call_args_list], [(PHOTO, 8), (CLIP, 4)])
        self.assertFalse(list(self.folder.iterdir()))

    def test_corrupt_file_fails_decoding_and_leaves_nothing(self):
        with patch.object(web_media, "retrieve", return_value=(".png", self.png[:12])):
            with self.assertRaisesRegex(ValueError, "decode"):
                web_media.prepare([PHOTO], self.folder)
        self.assertFalse(list(self.folder.iterdir()))

    def test_timeout_keeps_url_out_of_command_and_diagnostics(self):
        with patch.object(web_media.subprocess, "run", side_effect=subprocess.TimeoutExpired("worker", 20)) as worker:
            with self.assertRaisesRegex(ValueError, "timed out") as exc:
                web_media.prepare([PHOTO], self.folder)
            self.assertNotIn(PHOTO, str(exc.exception))
            self.assertNotIn(PHOTO, worker.call_args.args[0])
            self.assertEqual(json.loads(worker.call_args.kwargs["input"]), [PHOTO, 32 << 20])
            self.assertEqual(worker.call_args.kwargs["timeout"], 20)
        self.assertFalse(list(self.folder.iterdir()))

    @unittest.skipUnless(os.name == "posix", "POSIX process groups")
    def test_conversion_timeout_stops_codec_group(self):
        with patch.object(web_media.subprocess, "Popen") as child, patch.object(web_media.os, "killpg") as stop:
            worker = child.return_value.__enter__.return_value
            worker.wait.side_effect = subprocess.TimeoutExpired("decoder", 150)
            with self.assertRaisesRegex(ValueError, "150 seconds"):
                web_media.convert(self.folder / "test.disk", [self.folder / "Web-1.png"])
            self.assertTrue(child.call_args.kwargs["start_new_session"])
            stop.assert_called_once_with(worker.pid, web_media.signal.SIGKILL)


if __name__ == "__main__":
    unittest.main()
