# SPDX-License-Identifier: GPL-2.0-only
"""Interactive CPython tracing from both Code and the Aster shell."""
import argparse
from pathlib import Path
import sys
import time
from tempfile import TemporaryDirectory
from guest import Guest, INK, firmware
from smoke import ROOT, MEDIA, check, checks

sys.path.insert(0, str(ROOT / "tools"))
import home

STOP = "runtime: waiting for line input"



def pause(v, action, name=None, expected=None, position=None):
    before = v.log.read_text().count(STOP)
    if isinstance(action, str):
        v.line(action)
    else:
        action()
    v.wait_for(STOP, before+1, 15)
    if expected:
        v.expect(name, expected)
    if position:
        v.expect(name+"-line", "Paused on line "+str(position), color=INK, font=0)
    time.sleep(.1)


def code(qemu, out, tmp):
    disk = tmp/"Draft.disk"
    disk.write_bytes((MEDIA/"Workspace.disk").read_bytes())
    with Guest(qemu, out, "edit-debug", home=disk, ram=160, cpu="max") as v:
        v.key("ctrl-n")
        v.key("ctrl-l")
        v.line("python")
        v.key("ctrl-i")
        source = ('def score(values, scale):\n    total = sum(values)\n'
                  '    points = total * scale\n    return points\n\n'
                  'items = [5, 11, 19, 22]\nprint("Score", score(items, 7))')
        v.type_text(source)
        v.key("ctrl-g")
        v.line("3")
        v.key("ctrl-semicolon")
        v.key("ctrl-home")
        v.line("# Match points")
        pause(v, lambda:v.key("ctrl-shift-d"), "break", "/work/main.py:4 in score", 4)
        check(v.rgb(38, 237) == 0xe04555 and v.rgb(537, 238) == 0xfff2bb,
              "Breakpoint moved with inserted line and Code highlighted the paused source")
        pause(v, "locals", "values", "total = 57", 4)
        pause(v, "watch total * scale", "watch", "total * scale = 399")
        pause(v, "w", "stack", "/work/main.py:8 in <module>")
        pause(v, "up", "outer", position=8)
        pause(v, "p sum(items) * 12", "evaluate", "684")
        pause(v, "down", "inner", position=4)
        pause(v, lambda:v.click(483,598), "step", "return points", 5)
        pause(v, "p points", "points", "399")
        v.click(563,598)
        v.done(0)
        v.expect("debug-score", "Score 399")
        v.key("f3")
        v.key("ctrl-s")
        v.line("score.py")
        v.wait_for("committed generation 1")
        v.key("ctrl-ret")
        v.done(1)
        v.expect("normal-score", "Score 399")
        v.key("f3")
        # Remove the earlier break in the gutter. Pause on the first line
        # and step over the definition, then advance into the function.
        v.click(38,237)
        v.mouse(1170,585)
        pause(v, lambda:v.key("ctrl-shift-d"), "entry", "debugger", 2)
        pause(v, "next", "items", position=7)
        pause(v, "n", "invoke", position=8)
        pause(v, lambda:v.click(409,598), "into", position=3)
        v.key("ctrl-c")
        v.done(2,4)
        v.expect("cancel", "Stopped by user.")
        v.poweroff()
    result, warnings = home.inspect(disk.read_bytes())
    check(not warnings and result.files["score.py"] == ("# Match points\n"+source).encode(),
          "Debugging did not change the text being edited")


def shell(qemu, ovmf, out, tmp):
    disk = tmp/"Program.disk"
    initial = home.build({
        "item.py":b'from calc import price\nimport sys\nn=int(sys.argv[1])\nprint("value",price(n,7))\n',
        "calc.py":b'def price(n, k):\n    return n*k\n',
        "loop.py":b"total=0\nfor i in range(12):\n    total += i\nprint('sum',total)\n",
        "error.py":b'margin=29\nfactor=0\nprint(margin//factor)\n',
        "bad.py":b'for i in [1, 2]\n    print(i)\n',
        "write.py":b'open("x.txt","w").write("unfinished")\nprint("after write")\n',
        "echo.py":b'answer = input("How many? ")\nprint("length",len(answer))\n'
    })
    disk.write_bytes(initial)
    with Guest(qemu, out, "shell-debug", home=disk, ram=128,
               firmware=firmware(ovmf), cpu="max") as v:
        v.key("f4")
        pause(v, "debug item.py calc.py -- 93", "py-file", "Python debugger")
        pause(v, "b calc.py:2", "module-break", "Breakpoint at /work/calc.py:2")
        pause(v, "c", "module", "Paused at /work/calc.py:2")
        pause(v, "p n*k", "expression", "651")
        pause(v, "locals", "module-values", "n = 93")
        v.line("c")
        v.done(0)
        v.expect("cost","value 651")
        v.run("run item.py calc.py -- 93", "value 651","normal")
        pause(v, "debug loop.py")
        pause(v, "b 3 if i == 9")
        pause(v, "c", "conditional", "Paused at /work/loop.py:3")
        pause(v, "locals", "iteration", "i = 9")
        pause(v, "p total * 17", "before-addition", "612")
        pause(v, "p missing", "invalid-name", "NameError")
        pause(v, "b 999", "invalid-line", "does not exist")
        pause(v, "clear all", "clear-breaks", "Cleared")
        # Hundreds of lines of debugger help must not exhaust a job's
        # normal bounded output buffer and hide later prompts.
        for _ in range(28):
            pause(v, "h")
        pause(v, "p (total+1)*19", "after-many", "703")
        v.line("continue")
        v.done(2)
        v.expect("loop-result", "sum 66")
        pause(v, "debug error.py")
        pause(v, "c", "postmortem", "ZeroDivisionError")
        pause(v, "p margin**2", "fault-value", "841")
        v.line("q")
        v.done(3, 1)
        v.expect("post-exit", "Error at /work/error.py:3")
        v.run("debug bad.py","SyntaxError", "syntax",1)
        pause(v, "debug write.py -o x.txt")
        pause(v, "n")
        v.key("ctrl-d")
        v.done(5,1)
        v.expect("eof","Debugging cancelled")
        pause(v, "debug echo.py")
        pause(v, "c", "interactive", "How many?")
        v.line("olive")
        v.done(6)
        v.expect("entered", "length 5")
        check("user trap " not in v.log.read_text(), "No process traps in the debugging session")
        v.poweroff()
    check(disk.read_bytes() == initial, "Aborting before completion did not export a partial file")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--qemu", default="qemu-system-x86_64")
    p.add_argument("--ovmf", type=Path, default=Path("/usr/share/OVMF"))
    p.add_argument("--evidence", type=Path)
    a = p.parse_args()
    with TemporaryDirectory() as tmp:
        out = (a.evidence or Path(tmp)).resolve()
        out.mkdir(parents=True, exist_ok=True)
        code(a.qemu, out, Path(tmp))
        shell(a.qemu, a.ovmf, out, Path(tmp))
    print(len(checks), "checks passed")
