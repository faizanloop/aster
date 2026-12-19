# SPDX-License-Identifier: GPL-2.0-only
"""Drive Aster Code with PS/2 events. Verify displayed output and saved bytes."""
import argparse
from pathlib import Path
import sys
import time
from tempfile import TemporaryDirectory
from guest import Guest, firmware, INK
from smoke import ROOT, MEDIA, checks, check
sys.path.insert(0, str(ROOT / "tools"))
import home


def mode(vm, name):
    vm.key("ctrl-l")
    vm.line(name)


def editor(qemu, out, disk, tools):
    disk.write_bytes((MEDIA / "Workspace.disk").read_bytes())
    with Guest(qemu, out, "editor", ram=1024, tools=tools, home=disk) as v:
        k, type_in = v.key, v.type_text
        k("ctrl-n")
        k("ctrl-l")
        v.expect("languages", "React TSX", color=INK, font=2)
        v.line(".JS")
        source = ('const items = [7, 10, 21, 44]\n\nconst doubled = items.map(x => x * 2)\n'
                  'console.log("Basket", doubled.join(", "))')
        type_in(source)
        k("ctrl-h")
        type_in("doubled")
        k("tab")
        type_in("totals")
        v.save("replace")
        k("ctrl-ret")
        k("ctrl-z")
        k("ctrl-t")
        mode(v, "python")
        type_in('print("Total", 199 * 43)')
        k("ctrl-a")
        type_in("5")
        k("ctrl-tab")
        k("ctrl-y")
        k("ctrl-s")
        v.line("basket.js")
        v.wait_for("committed generation 1")
        k("ctrl-ret")
        v.done(0)
        v.expect("edited-js", "Basket 14, 20, 42, 88")
        k("f3")
        k("ctrl-shift-p")
        v.expect("command-list", "Find and replace", color=INK, font=2)
        k("esc")
        k("ctrl-tab")
        k("ctrl-z")
        k("ctrl-ret")
        v.done(1)
        v.expect("separate-undo", "Total 8557")
        k("f3")
        for i in range(100):
            k("ctrl-tab", .065)
        k("ctrl-shift-k")
        v.wait_for("Notes process stopped")
        k("ctrl-ret")
        v.done(2)
        v.expect("resume", "Total 8557")
        k("f3")
        k("ctrl-tab")
        k("ctrl-z")
        k("ctrl-shift-s")
        v.line("earlier.js")
        v.wait_for("committed generation 2")
        k("ctrl-a")
        k("ctrl-c")
        k("ctrl-t")
        k("ctrl-v")
        mode(v, "JavaScript")
        k("ctrl-g")
        v.line("3")
        k("ctrl-slash")
        v.save("comment")
        k("ctrl-z")
        k("ctrl-ret")
        v.done(3)
        v.expect("clipboard", "Basket 14, 20, 42, 88")
        k("f3")
        k("ctrl-t")
        mode(v, "Rust")
        k("ctrl-b")
        type_in('let data: Vec<i64> = (1..15).map(|n| n * n).collect();\nprintln!("{:?}", data);')
        v.save("four-tabs")
        k("ctrl-ret")
        time.sleep(1)
        v.save("compiling")
        v.done(4, 0, 120)
        v.expect("rust-in-code", "1, 4, 9, 16, 25, 36")
        check(v.log.read_text().count("ELF Notes ready") <= 5,
              "Repeated tab switches reuse isolated edit processes")
    saved, warnings = home.inspect(disk.read_bytes())
    check(not warnings and saved.files["basket.js"] == source.replace("doubled","totals").encode(),
          "Replace all and redo across tabs saved both replacements")
    check(saved.files["earlier.js"] == source.encode(),
          "Undo across 100 tab switches and a fault in a different tab recovered the original")


def project(qemu, ovmf, out, disk):
    files = {"helper.py": b'def multiply(n):return n*43', "readme.txt": b'Private file'}
    disk.write_bytes(home.build(files))
    with Guest(qemu, out, "code-project", ram=192, home=disk, firmware=firmware(ovmf)) as v:
        k, type_in = v.key, v.type_text
        k("ctrl-n")
        mode(v, "py")
        source = ('from helper import multiply\nimport sys\nvalue = multiply(int(sys.argv[1]))\n'
                  'print("product", value)\nprint(value, file=open("answer.txt", "w"))')
        type_in(source)
        k("ctrl-s")
        v.line("product.py")
        v.wait_for("committed generation 2")
        k("ctrl-shift-o")
        k("spc")
        k("tab")
        type_in("17")
        k("tab")
        type_in("answer.txt")
        v.save("project-settings")
        k("ctrl-ret")
        v.done(0)
        v.expect("project-from-editor", "product 731")
        v.expect("project-output", "Saved answer.txt to disk")
        v.poweroff()
    saved, warnings = home.inspect(disk.read_bytes())
    files.update({"product.py": source.encode(), "answer.txt": b"731\n"})
    check(not warnings and saved.files == files,
          "Saved editor inputs and selected output have the expected exact bytes")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qemu", default="qemu-system-x86_64")
    parser.add_argument("--ovmf", type=Path, default=Path("/usr/share/OVMF"))
    parser.add_argument("--tools", type=Path, default=MEDIA/"Tools.disk")
    parser.add_argument("--evidence", type=Path)
    a = parser.parse_args()
    with TemporaryDirectory() as tmp:
        out = (a.evidence or Path(tmp)).resolve()
        out.mkdir(parents=True, exist_ok=True)
        disk = Path(tmp) / "Home.disk"
        editor(a.qemu, out, disk, a.tools)
        project(a.qemu, a.ovmf, out, disk)
    print(len(checks), "checks passed")


if __name__ == "__main__":
    main()
