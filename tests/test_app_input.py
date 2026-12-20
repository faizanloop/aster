# SPDX-License-Identifier: GPL-2.0-only
"""Fast host-side tests for the application packager's input policy."""
from pathlib import Path
import json
import os
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from apps import MAX_MANIFEST, publish_disk, read_app, read_regular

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
    def test_duplicate_key(self):
        self.manifest.write_text('{"abi":"window-v2",' + json.dumps(self.fields)[1:])
        with self.assertRaisesRegex(ValueError, "duplicate manifest field"):
            read_app(self.manifest)
    def test_failed_flush_never_publishes_a_disk(self):
        before = list(self.folder.iterdir())
        with patch("apps.os.fsync", side_effect=OSError("simulated failure")):
            with self.assertRaises(OSError):
                publish_disk(self.folder / "out.disk", b"sample")
        self.assertEqual(list(self.folder.iterdir()), before)
    def test_subdirectory_not_sibling(self):
        for filename in ("folder/test.elf", "test.elf:stream"):
            with self.subTest(filename=filename), self.assertRaises(ValueError):
                self.check_manifest(dict(self.fields, file=filename))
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


class SignedDisks(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)
        self.key = self.folder / "owner.key"
        self.pub = self.folder / "owner.pub"
        self.tool("keygen", self.key, self.pub)
        self.first = self.folder / "first.disk"
        self.next = self.folder / "next.disk"
        self.words = ["sdk/programs/words.json", "--build", "sdk/programs/words.c"]
        self.tool("create", *self.words, "--key", self.key, "--out", self.first)

    def tool(self, *argv, error=None):
        result = subprocess.run([sys.executable, "tools/apps.py", *argv], cwd=ROOT,
                                capture_output=True, text=True)
        if error is None:
            self.assertEqual(result.returncode, 0, result.stderr)
        else:
            self.assertNotEqual(result.returncode, 0)
            self.assertIn(error, result.stderr)
        return result.stdout

    def test_inspect_install_verify_remove(self):
        self.assertIn("Console only", self.tool("inspect", *self.words))
        initial = self.first.read_bytes()
        self.tool("install", self.first, "sdk/programs/orbit.json", "--build", "sdk/programs/orbit.cpp",
                  "--key", self.key, "--out", self.next)
        self.assertEqual(initial, self.first.read_bytes())
        verified = self.tool("list", self.next, "--public", self.pub, "--verbose")
        self.assertIn("Window and focused input", verified)
        self.assertEqual(verified.count("ELF SHA-256"), 2)
        removed = self.folder / "removed.disk"
        self.tool("uninstall", self.next, "orbit", "--key", self.key, "--out", removed)
        self.assertEqual(initial, removed.read_bytes())
        self.tool("uninstall", self.next, "words", "--key", self.key, "--out", self.first,
                  error="first.disk")
        self.assertEqual(initial, self.first.read_bytes())

    def test_reject_changed_executable_and_untrusted_key(self):
        data = bytearray(self.first.read_bytes())
        data[4096] ^= 1
        self.next.write_bytes(data)
        self.tool("list", self.next, "--public", self.pub, error="program checksum mismatch")
        wrong = self.folder / "other.pub"
        self.tool("keygen", self.folder / "other.key", wrong)
        self.tool("list", self.first, "--public", wrong, error="untrusted signer")

    def test_update_needs_explicit_window_permission(self):
        manifest = self.folder / "words.json"
        fields = json.loads((ROOT / self.words[0]).read_text())
        fields.update(abi="window-v2", version="2")
        manifest.write_text(json.dumps(fields))
        args = ("update", self.first, manifest, "--build", self.words[2], "--key", self.key, "--out", self.next)
        self.tool(*args, error="--allow-abi-change")
        self.assertFalse(self.next.exists())
        self.tool(*args, "--allow-abi-change")
        self.assertIn("window-v2", self.tool("list", self.next, "--public", self.pub))

    def test_only_build_a_matching_sdk_source(self):
        self.tool("inspect", self.words[0], "--build", "sdk/programs/orbit.cpp", error="source stem")
        self.tool("inspect", "sdk/programs/stats.json", "--build", "sdk/programs/stats.c",
                  error="native or window ABI")

    def test_reject_ambiguous_or_reserved_names(self):
        manifest = self.folder / "words.json"
        fields = json.loads((ROOT / self.words[0]).read_text())
        manifest.write_text(json.dumps(fields))
        subprocess.run([sys.executable, "tools/sdk.py", self.words[2], self.folder / fields["file"]],
                       cwd=ROOT, check=True)
        options = ["--key", self.key, "--out", self.next]
        self.tool("update", self.first, manifest, manifest, *options, error="duplicate application")
        manifest.write_text(json.dumps(dict(fields, name="hello.elf")))
        self.tool("install", self.first, manifest, *options, error="built-in")
        self.assertFalse(self.next.exists())


if __name__ == "__main__":
    unittest.main()
