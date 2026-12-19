# SPDX-License-Identifier: GPL-2.0-only
"""End-to-end tests for the editor, interpreter and native application SDK."""

import argparse
import os
import re
import time
from pathlib import Path
from tempfile import TemporaryDirectory

from smoke import MEDIA, VM, check, checks

if not __debug__:
    raise SystemExit("Run tests with Python assertions enabled")

OUTPUT = 0xDCE7F9
INK = 0x12213A


class DeveloperVM(VM):
    def enter_code(self, code, submit=True):
        mapping = {
            "(": "shift-9",
            ")": "shift-0",
            '"': "shift-apostrophe",
            "'": "apostrophe",
            ":": "shift-semicolon",
            ";": "semicolon",
            "*": "shift-8",
            "+": "shift-equal",
            "=": "equal",
            ",": "comma",
            "[": "bracket_left",
            "]": "bracket_right",
            "<": "shift-comma",
            ">": "shift-dot",
        }
        for c in code:
            if c in mapping:
                self.key(mapping[c], 0.07)
            elif c.isupper():
                self.key("shift-" + c.lower(), 0.07)
            else:
                self.type(c, 0.06)
        if submit:
            self.key("ret", 0.36)
        else:
            time.sleep(0.23)

    def terminal_row(self, row, text):
        return self.has_text(326, 174 + 20 * row, text, 6, OUTPUT)


def test(qemu, tmp, firmware, loops):
    with DeveloperVM(qemu, tmp, "languages") as vm:
        vm.key("f4")
        commands = [
            ("app c Faizan", "Hello, Faizan! From C."),
            ("app cpp 5", "C++ sum of squares = 55"),
            ("app rust 10", "Rust Fibonacci = 55"),
            ("py print(6*7)", "42"),
            ("py print(9/2)", "4.5"),
            ("py import math; print(math.sqrt(49))", "7.0"),
            ("py print(2**80)", "1208925819614629174706176"),
        ]
        for code, _ in commands:
            vm.enter_code(code)
        vm.shot("languages")
        for i, (code, expect) in enumerate(commands):
            check(vm.terminal_row(2 + i * 2, expect), code + " produced " + expect)
        logs = vm.log.read_text()
        check(
            all(
                f"ELF {name} ready in ring 3" in logs
                for name in ("C example", "C++ example", "Rust example", "MicroPython")
            ),
            "All four runtimes or samples executed in user mode",
        )
        vm.submit("clear")
        vm.enter_code("py print(1/0)")
        vm.shot("exception")
        check(vm.terminal_row(4, "ZeroDivisionError"), "MicroPython rendered an exception")
        vm.enter_code("py while True: pass")
        vm.wait_for("script: exit status 2", timeout=30)
        time.sleep(0.25)
        vm.enter_code("py print(7+8)")
        vm.shot("timeout")
        check(
            vm.terminal_row(6, "Time limit reached") and vm.terminal_row(8, "15"),
            "A runaway script stopped and the next invocation succeeded",
        )
        vm.submit("clear")
        vm.enter_code("py import os")
        vm.shot("no_os")
        check(
            "script: exit status 3" not in vm.log.read_text()
            and vm.log.read_text().count("script: exit status 1") == 2,
            "The interpreter rejected an import of the OS module",
        )
        vm.submit("clear")
        vm.enter_code("py for i in range(8000): a=list(range(40))")
        vm.wait_for("script: exit status 0", count=9)
        vm.shot("gc")
        check(
            vm.terminal_row(2, "Done (no output)"),
            "Temporary list allocations exceeded the 512 KiB heap cumulatively and were reclaimed",
        )
        vm.key("ctrl-n")
        vm.enter_code(
            "import math\n\ndef distance(x, y):\n    return math.sqrt(x*x + y*y)\n\nfor a, b in [(3, 4), (5, 12)]:\n    print(a, b, distance(a, b))",
            False,
        )
        vm.key("ctrl-ret", 0.55)
        vm.shot("guide")
        check(
            vm.has_text(665, 190, "3 4 5.0", 6, OUTPUT)
            and vm.has_text(665, 210, "5 12 13.0", 6, OUTPUT),
            "The developer guide example printed both expected distances",
        )
    disk = tmp / "Work.disk"
    disk.write_bytes((MEDIA / "Blank.disk").read_bytes())
    with DeveloperVM(qemu, tmp, "drafts", disk) as vm:
        vm.key("ctrl-n")
        vm.enter_code("print(20+22)", False)
        vm.key("ctrl-s")
        vm.submit("work.py")
        vm.wait_for("committed generation 1")
        vm.key("ctrl-tab")
        vm.enter_code("private draft", False)
        vm.shot("other")
        check(
            vm.has_text(324, 229, "private draft", 6, INK),
            "The second tab displayed its own document",
        )
        vm.key("ctrl-tab")
        vm.key("ctrl-shift-k", 0.43)
        vm.wait_for("Notes process stopped")
        vm.key("ctrl-ret")
        # Saved .py files now run the separate CPython process. Wait for
        # the actual completion, then check the same VGA glyphs as before.
        vm.wait_for("script: exit status 0")
        time.sleep(0.22)
        vm.shot("draft_run")
        check(
            vm.has_text(31, 113, "work.py", 3, INK) and vm.has_text(665, 150, "42", 6, OUTPUT),
            "The first tab survived an editor exception and ran the restored Python text",
        )
        vm.key("f3")
        vm.key("ctrl-tab")
        vm.key("ctrl-shift-k", 0.37)
        vm.wait_for("Notes process stopped", count=2)
        vm.shot("recovered")
        check(
            vm.has_text(46, 165, "private draft", 6, INK),
            "An unsaved second draft survived switching and recovery",
        )
        vm.key("ctrl-s")
        vm.submit("draft.txt")
        vm.wait_for("committed generation 2")
        vm.key("f12")
        vm.key("r")
        vm.wait_for("Aster desktop ready", count=2)
        vm.key("f4")
        vm.submit("run work.py")
        vm.wait_for("script: exit status 0", count=2)
        time.sleep(0.22)
        vm.submit("cat draft.txt")
        vm.shot("after_restart")
        check(
            vm.terminal_row(2, "42") and vm.terminal_row(4, "private draft"),
            "A saved Python file ran and the other tab’s text was readable after reboot",
        )
        vm.key("f1")
        vm.submit("draft.txt")
        vm.key("end")
        vm.enter_code(" edited", False)
        vm.key("f4")
        vm.submit("write draft.txt external")
        vm.wait_for("committed generation 3")
        vm.key("f3")
        vm.key("ctrl-s", 0.3)
        vm.wait_for("store: stale note save refused")
        vm.shot("stale")
        check(
            "committed generation 4" not in vm.log.read_text(),
            "A stale overwrite was rejected without a new disk commit",
        )
        vm.key("ctrl-shift-s")
        vm.submit("copy.txt")
        vm.wait_for("committed generation 4")
        vm.key("f12")
        vm.key("r")
        vm.wait_for("Aster desktop ready", count=3)
        vm.wait_for("mounted generation 4")
        check(True, "Conflict and Save a copy survived a second guest restart")
        vm.key("f4")
        vm.submit("clear")
        vm.submit("cat draft.txt")
        vm.submit("cat copy.txt")
        vm.shot("copies")
        check(
            vm.terminal_row(2, "external") and vm.terminal_row(4, "private draft edited"),
            "Save a copy preserved both writers’ text",
        )
        vm.key("f2")
        for _ in range(5):
            vm.key("down")
        vm.key("delete")
        vm.key("ret")
        vm.wait_for("committed generation 5")
        vm.key("ctrl-z")
        vm.wait_for("committed generation 6")
        vm.key("f4")
        vm.submit("cat copy.txt")
        vm.shot("revived")
        check(
            vm.terminal_row(6, "private draft edited"), "Undo delete restored the removed document"
        )
    with DeveloperVM(qemu, tmp, "example", ram=256, firmware=firmware) as vm:
        vm.shot("home")
        vm.click(482, 247)
        time.sleep(0.28)
        vm.shot("template")
        check(
            vm.has_text(309, 177, "Example.py", 3, INK),
            "The Welcome button opened the Python example using PS/2 mouse input",
        )
        vm.click(704, 182)
        vm.wait_for("script: exit status 0")
        time.sleep(0.22)
        vm.shot("python")
        check(
            vm.has_text(665, 150, "1 squared = 1", 6, OUTPUT)
            and vm.has_text(665, 230, "5 squared = 25", 6, OUTPUT),
            "UEFI ran a multiline function and loop from the editor using the Run Python button",
        )
        vm.submit("app rust 12")
        vm.shot("uefi_native")
        check(
            vm.has_text(665, 270, "Rust Fibonacci = 144", 6, OUTPUT),
            "The same UEFI guest ran the Rust application",
        )
    if loops:
        with DeveloperVM(qemu, tmp, "stress", ram=64) as vm:
            lines = vm.log.read_text()
            pages = int(re.search(r"memory pool (\d+)", lines)[1])
            used = int(re.search(r"allocated KiB at desktop (\d+)", lines)[1]) // 4
            free = pages - used
            vm.key("f4")
            vm.submit("devcheck")
            vm.wait_for("script: exit status 0", count=1000, timeout=110)
            time.sleep(0.4)
            vm.shot("lifetime")
            check(
                vm.terminal_row(2, f"1000 executions / free pages {free} -> {free}"),
                "1000 native launches returned to the original free-page count",
            )
            vm.key("ctrl-n")
            vm.enter_code("recover this", False)
            for i in range(100):
                vm.key("ctrl-shift-k", 0.12)
                vm.wait_for("ELF Notes ready in ring 3", count=i + 2)
            time.sleep(0.4)
            vm.shot("repeat")
            check(
                vm.has_text(324, 229, "recover this", 6, INK)
                and vm.log.read_text().count("Notes process stopped") == 100,
                "100 isolated editor exceptions preserved the same unsaved draft",
            )
            vm.key("ctrl-n")
            vm.key("ret")
            vm.key("alt-f4")
            vm.key("f4")
            vm.submit("mem")
            vm.shot("after_stress")
            check(
                vm.terminal_row(4, f"{free * 4} / {pages * 4} KiB free"),
                "Closing the recovered editor released all its user pages",
            )
    print(len(checks), "developer checks passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--qemu", default=os.getenv("QEMU", "qemu-system-x86_64"))
    parser.add_argument("--ovmf", type=Path, default=Path(os.getenv("OVMF_DIR", "/usr/share/OVMF")))
    parser.add_argument("--output", type=Path)
    parser.add_argument("--stress", action="store_true")
    args = parser.parse_args()
    fw = args.ovmf / "OVMF_CODE_4M.fd", args.ovmf / "OVMF_VARS_4M.fd"
    if args.output:
        args.output.mkdir(parents=True)
        test(args.qemu, args.output.resolve(), fw, args.stress)
    else:
        with TemporaryDirectory() as folder:
            test(args.qemu, Path(folder), fw, args.stress)
