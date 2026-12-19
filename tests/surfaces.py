# SPDX-License-Identifier: GPL-2.0-only
"""Exercise interactive previews, window isolation and real application input."""
import argparse
from pathlib import Path
import sys
from tempfile import TemporaryDirectory
import time

from guest import Guest, firmware, disk_args, INK
from smoke import ROOT, MEDIA, check, checks
sys.path.insert(0, str(ROOT / "tools"))
import builds
import home


def count(v):
    return v.log.read_text().count("script: exit status ")


def title(v, name, text, font=4, color=INK):
    v.expect(name, text, font=font, color=color, timeout=70)


def launch(v, code, name, text, key, output, font=4, label="Preview"):
    before = count(v)
    v.line(code)
    title(v, name, text, font=font)
    check(v.text_on_screen(label, color=0x9eb8d8, font=0), f"{name} has a {label} badge")
    check(not v.text_on_screen("Signed app", color=0x9eb8d8, font=0),
          "Preview cannot claim the signed program badge")
    v.key(key)
    v.done(before)
    v.expect(name+"-result", output)


def react(v):
    before = count(v)
    cmd = "score.tsx helper.ts data.json"
    v.line("preview " + cmd + " -- 4")
    title(v, "react-initial", "Points 28", 5)
    v.expect("effect", "Online", color=0x536885, font=0)
    v.click(475, 356)
    v.mouse(1170, 585)
    title(v, "react-click", "Points 49", 5)
    v.key("tab")
    v.key("tab")
    v.type_text("Oat")
    v.key("backspace")
    v.key("k")
    title(v, "react-field", "Label Oak", 3)
    v.key("shift-tab")
    v.key("ret")
    title(v, "react-reset", "Points 0", 5)
    v.key("esc")
    v.done(before, 4)
    # Match an unwrapped attribute on the default width terminal.
    v.run("run " + cmd + " -- 8", 'progress value="8"', "react-html")
    before = count(v)
    v.line("preview fail.jsx")
    v.expect("on-click", "Process value", color=0xffffff, font=2, timeout=8)
    v.key("ret")
    v.done(before, 1)
    v.expect("react-exception", "RangeError: selection out of range")
    v.run("run events.py", "window unavailable", "revoked-on-failure")
    v.run("preview score.tsx", "Include ./helper", "missing-import", 1)


def direct(v):
    v.run("run events.py", "window unavailable", "unprivileged")
    before = count(v)
    v.line("preview events.py")
    v.expect("raw", "events.py", color=0xf2f6ff, font=2, timeout=10)
    deadline = time.monotonic()+4
    # QMP can sample a physical framebuffer mid-scanout. Wait for both edges.
    while v.rgb(410, 230) != 0x3560cc or v.rgb(877, 494) != 0x3560cc:
        if time.monotonic() > deadline:
            raise AssertionError("incomplete frame")
        v.save("raw")
    check(v.rgb(410, 230) == v.rgb(877, 494) == 0x3560cc,
          "Split frame completed, first and last rows agree")
    v.click(605, 355)
    v.mouse(1170, 585)
    v.done(before)
    v.expect("click", "clicked 205 129")
    v.run("run events.py", "window unavailable", "revoked")
    before = count(v)
    v.line("preview prompt.py")
    title(v, "before-input", "Press Enter")
    v.key("ret")
    v.expect("prompt", "Side length?")
    v.line("17")
    title(v, "after-input", "Volume 4913")
    v.key("ret")
    v.done(before)
    v.expect("input-succeeded", "Volume 4913")


def typed(v):
    v.key("ctrl-n")
    v.key("ctrl-l")
    v.line("jsx")
    v.key("ctrl-i")
    v.type_text('export default function App() {\n'
                '  const [n, set] = React.useState(21)\n'
                '  return <main>\n'
                '    <small>GEOMETRY</small>\n'
                '    <h1>Area {n * n}</h1>\n'
                '    <p>Side length {n}</p>\n'
                '    <button onClick={() => set(n+1)}>\n'
                '      Grow square\n'
                '    </button>\n'
                '  </main>\n'
                '}')
    v.key("ctrl-shift-r")
    title(v, "editor-preview", "Area 441", 5)
    v.key("ret")
    title(v, "editor-updated", "Area 484", 5)
    v.key("ctrl-c")
    v.done(0, 4)
    v.key("f3")
    v.key("ctrl-s")
    v.line("square.jsx")
    v.wait_for("committed generation 1")
    v.poweroff()


def test(qemu, ovmf, out, tmp, tools):
    sources = tmp/"Home.disk"
    target = tmp/"Builds.disk"
    programs = {p.name:p.read_bytes() for p in (ROOT/"tests/programs/window").iterdir() if p.is_file()}
    original = home.build(programs)
    sources.write_bytes(original)
    builds.create(target)
    extra = disk_args(target, "builds", False)
    with Guest(qemu, out, "graphics", home=sources, cpu="max", ram=256, extra=extra) as v:
        v.key("f4")
        direct(v)
        react(v)
        launch(v, "preview forest.py", "py-window", "Evergreen", "s", "key 115")
        launch(v, "preview river.mjs", "js-window", "River", "s", "pressed 115", 5)
        launch(v, "preview Studio.java -- 83", "java-window", "Squared 6889", "j", "Java key 106")
        launch(v, "preview sample.c -- Studio", "c-window", "Studio", "p", "Received 112")
        v.run("build paint sample.c", "Built paint", "build-window")
        v.run("start paint", "not granted", "local-denied", 1)
        check("user trap " not in v.log.read_text(), "No unplanned faults during preview tests")
        v.poweroff()
    if tools:
        with Guest(qemu, out, "compiled-ui", home=sources, ram=1024, tools=tools, cpu="max") as v:
            v.key("f4")
            launch(v, "preview --gcc sample.c -- Pixels", "gcc-window", "Pixels", "p", "Received 112")
            launch(v, "preview drawing.cpp", "cpp-window", "Native C++", "p", "Received 112")
            launch(v, "preview circle.rs", "rust-window", "Total: 144", "a", "Rust received 97")
            v.poweroff()
    check(sources.read_bytes() == original, "All the supplied files remain byte-for-byte intact")
    with Guest(qemu, out, "windows-uefi", ram=128, firmware=firmware(ovmf), extra=extra) as v:
        v.key("f4")
        launch(v, "start --window paint Aurora", "window-cold", "Aurora", "p", "Received 112",
               label="Local build")
        check("ELF /local/paint ready" in v.log.read_text(),
              "UEFI loaded the persisted program without source or Tools")
        v.poweroff()
    workspace = tmp/"Edit.disk"
    workspace.write_bytes((MEDIA/"Workspace.disk").read_bytes())
    with Guest(qemu, out, "typed", cpu="Conroe", home=workspace, ram=96) as v:
        typed(v)
    files, warnings = home.inspect(workspace.read_bytes())
    check(not warnings and b"onClick={() => set(n+1)}" in files.files["square.jsx"],
          "JSX typed in Code, previewed unsaved, updated and then saved on 96 MiB")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--qemu", default="qemu-system-x86_64")
    p.add_argument("--ovmf", type=Path, default=Path("/usr/share/OVMF"))
    p.add_argument("--tools", type=Path, default=MEDIA/"Tools.disk")
    p.add_argument("--core", action="store_true")
    p.add_argument("--evidence", type=Path)
    a = p.parse_args()
    with TemporaryDirectory() as tmp:
        out = (a.evidence or Path(tmp)).resolve()
        out.mkdir(parents=True, exist_ok=True)
        test(a.qemu, a.ovmf, out, Path(tmp), None if a.core else a.tools)
    print(len(checks), "checks passed")
