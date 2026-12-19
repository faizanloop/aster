# SPDX-License-Identifier: GPL-2.0-only
import contextlib
import io
import os
from pathlib import Path
import sys
import stat
import subprocess
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from run import state_disk, state_lock
from home import V2, build, label
from reader_lab import qemu_flags, reconnect_settings

class ReaderLabOptions(unittest.TestCase):
    def test_reconnect_flags_by_qemu_version(self):
        for version, expected in (("8.2.2", "reconnect=1"),
                                  ("9.2.0", "reconnect-ms=100"),
                                  ("10.0.0", "reconnect-ms=100")):
            with self.subTest(version=version), patch(
                    "reader_lab.subprocess.check_output",
                    return_value=f"QEMU emulator version {version} (test)"):
                option, wait = reconnect_settings("qemu-system-x86_64")
                flags = qemu_flags(12400, option)
                self.assertEqual(option, expected)
                self.assertIn("host=127.0.0.1", flags[1])
                self.assertIn("restrict=on", flags[3])
                self.assertGreater(wait, 0)


class HomeTemplate(unittest.TestCase):
    def setUp(self):
        self.tmp=TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.folder=Path(self.tmp.name)
        self.template=self.folder/"Workspace.disk"
        self.template.write_bytes(build({}))
    def create(self):
        with state_lock(self.folder), contextlib.redirect_stdout(io.StringIO()):
            return state_disk(self.folder,"Home",self.template,{V2:label(2)})
    def test_creates_separate_state(self):
        made=self.create()
        self.assertEqual(made.read_bytes(),self.template.read_bytes())
        self.assertEqual(made.stat().st_nlink,1)
        self.assertNotEqual(made.stat().st_ino,self.template.stat().st_ino)
    def test_preserves_existing_state(self):
        out=self.folder/"Home.disk"
        expected=build({"kept.txt":b"Keep me."})
        out.write_bytes(expected)
        self.assertEqual(self.create().read_bytes(),expected)
        self.assertEqual(self.template.read_bytes(),build({}))
    def test_refuses_invalid_existing_file(self):
        out=self.folder/"Home.disk"
        out.write_bytes(b"do not overwrite")
        with self.assertRaises(ValueError): self.create()
        self.assertEqual(out.read_bytes(),b"do not overwrite")
    def test_refuses_linked_template_alias(self):
        out=self.folder/"Home.disk"
        os.link(self.template,out)
        with self.assertRaises(ValueError): self.create()
        self.assertEqual(self.template.read_bytes(),build({}))

    def test_existing_valid_works_without_template(self):
        out = self.create()
        self.template.unlink()
        self.assertEqual(self.create(), out)

    def test_wrong_label_at_right_size_rejected(self):
        out = self.folder / "Home.disk"
        out.write_bytes(b"X" * V2)
        with self.assertRaises(ValueError):
            self.create()
        self.assertEqual(out.stat().st_size, V2)

    def test_failed_copy_never_publishes_partial_state(self):
        def fail(src, dst, *_):
            dst.write(src.read(128))
            raise OSError("simulated write failure")
        with patch("run.shutil.copyfileobj", side_effect=fail), self.assertRaises(OSError):
            self.create()
        self.assertFalse((self.folder / "Home.disk").exists())
        self.assertEqual(list(self.folder.glob(".aster-state-*")), [])
        self.assertTrue(self.create().is_file())

    def test_rejects_nonregular_lock_file(self):
        (self.folder / ".aster.lock").mkdir()
        with self.assertRaises(ValueError):
            self.create()
        self.assertFalse((self.folder / "Home.disk").exists())

    def test_rejects_linked_lock_file(self):
        other = self.folder / "unrelated"
        other.write_bytes(b"keep")
        os.link(other, self.folder / ".aster.lock")
        with self.assertRaises(ValueError):
            self.create()
        self.assertEqual(other.read_bytes(), b"keep")

    @unittest.skipUnless(os.name == "posix", "mode and FIFO checks require POSIX")
    def test_new_lock_is_private(self):
        with state_lock(self.folder):
            self.assertEqual(stat.S_IMODE((self.folder / ".aster.lock").stat().st_mode) & 0o077, 0)

    @unittest.skipUnless(hasattr(os, "mkfifo"), "FIFO check requires mkfifo")
    def test_refuses_fifo_lock(self):
        os.mkfifo(self.folder / ".aster.lock")
        with self.assertRaises(ValueError):
            self.create()

    def test_publication_does_not_replace_a_new_destination(self):
        out = self.folder / "Home.disk"
        existing = build({"existing.txt": b"keep"})
        method = "rename" if os.name == "nt" else "link"
        publish = getattr(os, method)

        def destination_appears(source, destination):
            destination.write_bytes(existing)
            return publish(source, destination)

        with patch(f"run.os.{method}", side_effect=destination_appears):
            with self.assertRaisesRegex(ValueError, "keeping"):
                self.create()
        self.assertEqual(out.read_bytes(), existing)
        self.assertEqual(list(self.folder.glob(".aster-state-*")), [])

    def test_one_launcher_at_a_time_and_reopen(self):
        with state_lock(self.folder):
            with self.assertRaises(ValueError):
                self.create()
            self.assertFalse((self.folder / "Home.disk").exists())
        self.assertTrue(self.create().is_file())

    def test_process_exit_releases_lock(self):
        snippet = (
            "import sys,time; from pathlib import Path; from run import state_lock;"
            "\nwith state_lock(Path(sys.argv[1])):"
            "\n print('locked',flush=True); time.sleep(20)"
        )
        env = {**os.environ, "PYTHONPATH": str(Path(__file__).resolve().parents[1] / "tools")}
        child = subprocess.Popen([sys.executable, "-c", snippet, str(self.folder)],
                                 stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env, text=True)
        try:
            self.assertEqual(child.stdout.readline().strip(), "locked")
            with self.assertRaises(ValueError):
                self.create()
        finally:
            child.terminate()
            child.communicate(timeout=5)
        self.assertTrue(self.create().is_file())

if __name__=="__main__":
    unittest.main()
