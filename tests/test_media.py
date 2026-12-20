# SPDX-License-Identifier: GPL-2.0-only
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import media


class Library(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)
        self.library = self.folder / "Library.disk"
        self.png = self.folder / "colors.png"
        image = Image.new("RGBA", (4, 1))
        image.putdata([(255, 0, 0, 255), (0, 255, 0, 255), (0, 0, 255, 255), (255, 255, 255, 0)])
        image.save(self.png)

    def test_color_order_alpha_dimensions_and_offsets(self):
        jpg = self.folder / "wide.JPG"
        Image.new("RGB", (1280, 320), "white").save(jpg)
        items = media.create(self.library, [self.png, jpg])
        self.assertEqual(items, [("colors.png", 4, 1, 1, 0), ("wide.JPG", 640, 160, 1, 0)])
        raw = self.library.read_bytes()
        self.assertEqual(raw[:12], b"ASTMED01\x02\x00\x00\x00")
        if os.name == "posix":
            self.assertEqual(self.library.stat().st_mode & 0o077, 0)
        self.assertEqual(len(raw) % 512, 0)
        self.assertEqual(struct.unpack_from("<6I", raw, 512 + 40), (4, 1, 1, 0, 2560, 8))
        self.assertEqual(struct.unpack_from("<6I", raw, 576 + 40), (640, 160, 1, 0, 2568, 204800))
        self.assertEqual(raw[2560:2568], bytes.fromhex("00f8 e007 1f00 0000"))
        self.assertEqual(raw[2568:2568 + 204800], b"\xff" * 204800)
        self.assertFalse(any(raw[2568 + 204800:]))

    def test_reject_invalid_metadata(self):
        media.create(self.library, [self.png])
        raw = self.library.read_bytes()
        for offset, value in ((0, 0), (8, 0), (8, 33), (512, 0), (552, 641),
                              (556, 0), (560, 7201), (564, 10), (568, 2559), (572, 7)):
            with self.subTest(offset=offset, value=value):
                invalid = bytearray(raw)
                struct.pack_into("<I", invalid, offset, value)
                self.library.write_bytes(invalid)
                with self.assertRaises(ValueError):
                    media.validate(self.library)
        for invalid in (raw[:-1], raw[:-512], raw + bytes(512)):
            self.library.write_bytes(invalid)
            with self.assertRaises(ValueError):
                media.validate(self.library)

    def test_failures_leave_no_partial_library(self):
        bad = self.folder / "bad.png"
        bad.write_bytes(b"invalid")
        unknown = self.folder / "playlist.m3u8"
        unknown.write_bytes(b"#EXTM3U")
        for paths in ([], [self.png] * 33, [self.png, self.png], [self.png, bad], [unknown]):
            with self.subTest(paths=paths), self.assertRaises(ValueError):
                media.create(self.library, paths)
        self.assertEqual(set(self.folder.iterdir()), {self.png, bad, unknown})

    @unittest.skipUnless(os.name == "posix", "POSIX symlink checks")
    def test_refuse_links(self):
        linked = self.folder / "other.png"
        linked.symlink_to(self.png)
        with self.assertRaises(ValueError):
            media.create(self.library, [linked])
        self.library.symlink_to(self.folder / "missing")
        with self.assertRaises(FileExistsError):
            media.create(self.library, [self.png])

    def test_no_overwrite_even_during_publication(self):
        method = "rename" if os.name == "nt" else "link"
        publish = getattr(os, method)

        def race(source, destination):
            destination.write_bytes(b"keep")
            publish(source, destination)

        with patch(f"media.os.{method}", side_effect=race), self.assertRaises(FileExistsError):
            media.create(self.library, [self.png])
        self.assertEqual(self.library.read_bytes(), b"keep")

    def test_clip_restricts_formats_and_bounds_time_and_output(self):
        mp4 = self.folder / "short.mp4"
        mp4.write_bytes(b"fixture")
        with patch("media.subprocess.run", side_effect=subprocess.TimeoutExpired("ffmpeg", 120)) as run:
            with self.assertRaisesRegex(ValueError, "120 seconds"):
                media.create(self.library, [mp4])
        command = run.call_args.args[0]
        self.assertNotIn(str(mp4), command)
        self.assertEqual(command[command.index("-protocol_whitelist") + 1], "fd")
        self.assertEqual(command[command.index("-f") + 1], "mov")
        self.assertEqual(command[command.index("-i") + 1], "fd:")
        self.assertEqual(command[command.index("-frames:v") + 1], "7201")
        self.assertEqual(run.call_args.kwargs["timeout"], 120)
        self.assertFalse(self.library.exists())

    def require_ffmpeg(self):
        if not shutil.which("ffmpeg"):
            self.skipTest("FFmpeg optional for pictures")
        protocols = subprocess.check_output(["ffmpeg", "-hide_banner", "-protocols"], text=True)
        if "fd" not in protocols.split():
            self.skipTest("FFmpeg lacks the fd protocol")

    def test_mp4_with_trailing_index(self):
        self.require_ffmpeg()
        mp4 = self.folder / "video.mp4"
        # A normal MP4 ends with its index, so playback needs seekable input.
        subprocess.run(["ffmpeg", "-nostdin", "-loglevel", "error", "-f", "rawvideo",
                        "-pixel_format", "rgb24", "-video_size", "32x18", "-framerate", "4",
                        "-i", "pipe:0", "-c:v", "mpeg4", "-threads", "1", str(mp4)],
                       input=bytes(4 * 32 * 18 * 3), check=True, timeout=15)
        self.assertEqual(media.create(self.library, [mp4]), [("video.mp4", 320, 180, 10, 10)])

    def test_gif_motion_and_maximum_frames(self):
        self.require_ffmpeg()
        gif = self.folder / "motion.gif"
        red, blue = (Image.new("RGB", (32, 18), c) for c in ("red", "blue"))
        red.save(gif, save_all=True, append_images=[blue], duration=500, loop=0)
        with patch("media.MAX_FRAMES", 3), self.assertRaisesRegex(ValueError, "remaining 3 frames"):
            media.create(self.library, [gif], fps=4)
        self.assertFalse(self.library.exists())
        after = self.folder / "after.png"
        after.write_bytes(self.png.read_bytes())
        items = media.create(self.library, [self.png, gif, after], fps=4)
        self.assertEqual(items[1], ("motion.gif", 320, 180, 4, 4))
        raw = self.library.read_bytes()
        stride = 320 * 180 * 2
        center = 2568 + stride // 2 + 320
        first, last = (struct.unpack_from("<H", raw, center + frame * stride)[0] for frame in (0, 3))
        self.assertGreater(first >> 11, 27)
        self.assertGreater(last & 31, 27)
        self.assertEqual(raw[2568 + 4 * stride:2576 + 4 * stride], raw[2560:2568])


if __name__ == "__main__":
    unittest.main()
