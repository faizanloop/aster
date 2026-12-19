# SPDX-License-Identifier: GPL-2.0-only
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import boot_report as report


class BootReport(unittest.TestCase):
    def test_both_modes_and_failure_exit(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(report,"ROOT",Path(tmp)):
            media = Path(tmp)/"media/workshop-core"
            media.mkdir(parents=True)
            for name in ("Aster12.iso","Aster12-UEFI.img"):
                (media/name).write_bytes(b"fixture")
            with patch.object(report,"identify",return_value=None), patch.object(sys,"argv",["test"]), \
                 patch("sys.stdout",new_callable=io.StringIO) as out, \
                 patch("subprocess.run",side_effect=[
                     subprocess.CompletedProcess([],1),subprocess.CompletedProcess([],0)]) as run:
                self.assertEqual(report.main(),1)
                self.assertNotIn(tmp,out.getvalue())
                data=json.loads(out.getvalue())
                self.assertEqual(data["bios"]["result"],"check failed")
                self.assertEqual(data["uefi"]["result"],"pass")
                for i,call in enumerate(run.call_args_list):
                    cmd=call.args[0]
                    self.assertIn("--check",cmd)
                    self.assertNotIn("--state",cmd)
                    self.assertEqual("--uefi" in cmd,bool(i))

    def test_missing_image_never_launches(self):
        with tempfile.TemporaryDirectory() as tmp, patch("subprocess.run") as run:
            self.assertIn("missing",report.measure(Path(tmp),"bios","qemu","ovmf")["result"])
            run.assert_not_called()
