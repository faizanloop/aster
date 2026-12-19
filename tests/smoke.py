# SPDX-License-Identifier: GPL-2.0-only
"""Black-box boot, GUI, kernel, and filesystem checks. No host disk passthrough."""

import argparse
import hashlib
import json
import select
import shutil
import struct
import subprocess
import time
from pathlib import Path
from tempfile import TemporaryDirectory

if not __debug__:
    raise SystemExit("Run tests with Python assertions enabled")

ROOT = Path(__file__).resolve().parents[1]
MEDIA = ROOT / "media"
ISO = MEDIA / "Aster12.iso"
FONT = (ROOT / "user" / "fonts.bin").read_bytes()
checks = []


def check(condition, title):
    if not condition:
        raise AssertionError(title)
    print("PASS  " + title, flush=True)
    checks.append(title)


class VM:
    def __init__(
        self, qemu, tmp, name, drive=None, ram=128, iso=ISO, throttle=False, firmware=None, img=None, extra=(), secure=False, boot_timeout=30
    ):
        self.dir = tmp
        self.log = tmp / (name + ".log")
        self.xy = (640, 360)
        command = [
            qemu,
            "-machine",
            "pc",
            "-accel",
            "tcg",
            "-m",
            str(ram),
            "-rtc",
            "base=localtime",
            "-display",
            "none",
            "-nic",
            "none",
            "-vga",
            "std",
            "-boot",
            "order=d",
            "-cdrom",
            str(iso),
            "-serial",
            "file:" + str(self.log),
            "-qmp",
            "stdio",
        ]
        if firmware:
            code, template = firmware
            nvram = tmp / (name + ".fd")
            shutil.copyfile(template, nvram)
            image = img or MEDIA / "Aster12-UEFI.img"
            command = [
                qemu,
                "-machine",
                "q35,smm=on" if secure else "q35",
                "-accel",
                "tcg",
                "-m",
                str(ram),
                "-display",
                "none",
                "-nic",
                "none",
                "-rtc",
                "base=localtime",
                "-vga",
                "std",
                "-drive",
                "if=pflash,format=raw,readonly=on,file=" + str(code),
                "-drive",
                "if=pflash,format=raw,file=" + str(nvram),
                "-device",
                "qemu-xhci",
                "-drive",
                "if=none,id=stick,format=raw,readonly=on,file=" + str(image),
                "-device",
                "usb-storage,drive=stick,bootindex=1",
                "-serial",
                "file:" + str(self.log),
                "-qmp",
                "stdio",
            ]
        if drive:
            spec = "file=" + str(drive) + ",format=raw,if=ide,index=0"
            if throttle:
                spec += ",bps_wr=160000"
            command += ["-drive", spec]
        if secure:
            if not firmware:
                raise ValueError("Secure Boot requires UEFI")
            command.extend(["-global", "driver=cfi.pflash01,property=secure,value=on"])
        command.extend(extra)
        launched = time.monotonic()
        self.p = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE, bufsize=0)
        try:
            self.receive()
            self.qmp("qmp_capabilities")
            self.wait_for("Aster desktop ready", timeout=boot_timeout)
            self.boot_seconds = time.monotonic() - launched
        except Exception:
            self.quit()
            raise

    def receive(self):
        if not select.select([self.p.stdout], [], [], 12)[0]:
            raise TimeoutError("QEMU monitor timeout")
        data = self.p.stdout.readline()
        if not data:
            raise RuntimeError("QEMU stopped unexpectedly")
        return json.loads(data)

    def qmp(self, name, **args):
        req = {"execute": name, "arguments": args}
        self.p.stdin.write(json.dumps(req).encode() + b"\r\n")
        while True:
            reply = self.receive()
            if "error" in reply:
                raise RuntimeError(reply["error"])
            if "return" in reply:
                return reply["return"]

    def wait_for(self, mark, count=1, timeout=12):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            log = self.log.read_text() if self.log.exists() else ""
            if "PANIC" in log or "fault " in log:
                raise AssertionError(log)
            if log.count(mark) >= count:
                return log
            time.sleep(0.05)
        raise AssertionError(f"Boot or action timed out waiting for {mark}\n{log}")

    def hmp(self, command):
        result = self.qmp("human-monitor-command", **{"command-line": command})
        if result.strip():
            raise RuntimeError(result)

    def key(self, key, delay=0.15):
        self.hmp("sendkey " + key + " 20")
        time.sleep(delay)

    def type(self, s, delay=0.044):
        for char in s:
            self.key(
                {
                    " ": "spc",
                    ".": "dot",
                    "-": "minus",
                    "/": "slash",
                    "\n": "ret",
                    "_": "shift-minus",
                }.get(char, char),
                delay,
            )

    def submit(self, line):
        self.type(line)
        self.key("ret", 0.27)

    def mouse(self, x, y):
        a, b = self.xy
        self.hmp(f"mouse_move {x - a} {y - b}")
        self.xy = x, y
        time.sleep(0.13)

    def button(self, down):
        self.hmp("mouse_button " + str(int(down)))
        time.sleep(0.15)

    def click(self, x, y):
        self.mouse(x, y)
        self.button(True)
        self.button(False)

    def shot(self, name):
        path = self.dir / (name + ".ppm")
        self.qmp("screendump", filename=str(path))
        magic, size, depth, data = path.read_bytes().split(b"\n", 3)
        assert magic == b"P6" and depth == b"255"
        self.w, self.h = map(int, size.split())
        self.data = data
        assert len(data) == self.w * self.h * 3

    def rgb(self, x, y):
        i = (y * self.w + x) * 3
        return int.from_bytes(self.data[i : i + 3], "big")

    def has_text(self, x, y, s, font, color):
        """Check ink and contrast. A solid patch of the text color must fail."""
        hits = shadows = contrast = 0
        for ch in s:
            offset, dx, dy, w, h = struct.unpack_from(
                "<Ibbbb", FONT, (font * 95 + ord(ch) - 32) * 8
            )
            for i in range(w * h):
                value = FONT[offset + 1 + i // 2]
                a = (value & 15) if i % 2 else value >> 4
                if 7 < a < 15:
                    continue
                gx, gy = x + dx + i % w, y + dy + i // w
                if not (0 <= gx < self.w and 0 <= gy < self.h):
                    return False
                match = self.rgb(gx, gy) == color
                if a == 15:
                    hits += 1
                    if not match:
                        return False
                else:
                    shadows += 1
                    contrast += not match
                    if shadows == 4 and not contrast:
                        return False
            x += FONT[offset]
        return hits > 3 and (not shadows or contrast * 10 >= shadows * 9)

    def quit(self):
        if self.p.poll() is None:
            try:
                self.qmp("quit")
                self.p.wait(3)
            except (RuntimeError, TimeoutError, subprocess.TimeoutExpired, BrokenPipeError):
                self.p.kill()
                self.p.wait()
        self.p.stdin.close()
        self.p.stdout.close()

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.quit()


def test(qemu, tmp):
    iso = ISO.read_bytes()
    print(subprocess.check_output([qemu, "--version"], text=True).splitlines()[0])
    print("ISO SHA-256", hashlib.sha256(iso).hexdigest())
    catalog = 22 * 2048
    check(
        iso[32769:32774] == b"CD001"
        and sum(struct.unpack_from("<16H", iso, catalog)) % 65536 == 0
        and iso[catalog + 32] == 0x88,
        "ISO volume and El Torito validation checksum",
    )
    disk = tmp / "Home.disk"
    blank = (MEDIA / "Blank.disk").read_bytes()
    disk.write_bytes(blank)
    with VM(qemu, tmp, "fresh", disk) as vm:
        log = vm.wait_for("Aster desktop ready")
        check(
            "long mode" in log and "VBE 1280x720" in log and "PS/2 keyboard + mouse ready" in log,
            "x86-64 boot, VBE framebuffer, PS/2 detection",
        )
        vm.shot("desktop")
        check(vm.has_text(215, 215, "Aster 12", 5, 0x12213A), "Welcome rendered by ring 3 desktop")
        vm.mouse(270, 170)
        vm.button(True)
        vm.mouse(360, 210)
        vm.button(False)
        vm.shot("drag")
        check(
            vm.has_text(305, 255, "Aster 12", 5, 0x12213A),
            "PS/2 drag moved the window by 90 x 40 pixels",
        )
        vm.click(590, 668)
        vm.shot("notes")
        check(vm.has_text(309, 177, "Untitled.txt", 3, 0x12213A), "Dock click opened Notes")
        vm.type("fresh text")
        vm.key("ret")
        vm.type("second line")
        vm.key("ctrl-n")
        vm.key("esc")
        vm.key("ctrl-s")
        vm.submit("demo.txt")
        vm.wait_for("committed generation 1")
        check(
            b"fresh text\nsecond line\0" in disk.read_bytes(),
            "Cancel kept unsaved lines and Ctrl+S wrote the note",
        )
        vm.key("f4")
        vm.submit("probe")
        vm.wait_for("PASS: user probe blocked")
        vm.submit("bench")
        vm.wait_for("primes below 1000000 = 78498")
        vm.submit("result")
        vm.shot("terminal")
        check(
            b"PASS: user probe blocked" in vm.log.read_bytes(),
            "Supervisor read was blocked and the shell stayed usable",
        )
        check(
            "78498" in vm.log.read_text(),
            "Independent CPU worker returned the expected prime count",
        )
        check(
            vm.has_text(326, 294, "Worker: idle  /  last prime count: 78498", 6, 0xDCE7F9),
            "The shell displayed the worker result sent by the kernel",
        )
        vm.submit("write other.txt recoverable")
        vm.wait_for("committed generation 2")
        check(
            b"recoverable\0" in disk.read_bytes(),
            "Shell wrote a second snapshot through its mailbox",
        )
        vm.key("f7")
        vm.key("d")
        vm.wait_for("committed generation 3")
        vm.key("right")
        vm.wait_for("committed generation 4")
        time.sleep(0.8)
        vm.shot("settings")
        check(vm.rgb(600, 110) == 0x18243A, "Dark mode applied and settings committed")
        vm.key("f12")
        vm.key("r")
        log = vm.wait_for("Aster desktop ready", count=2)
        check("mounted generation 4" in log, "Guest-initiated restart remounted the disk")
        vm.shot("restarted")
        check(
            vm.rgb(340, 209) == 0x18243A and "PANIC" not in log,
            "Window theme persisted across restart",
        )
        vm.key("f4")
        vm.submit("cat demo.txt")
        vm.shot("readback")
        check(
            vm.has_text(326, 214, "fresh text", 6, 0xDCE7F9)
            and vm.has_text(326, 234, "second line", 6, 0xDCE7F9),
            "Both note lines rendered in Terminal after reboot",
        )
        vm.key("f12")
        vm.key("s")
        check(
            vm.p.wait(timeout=5) == 0 and "Power off" in vm.log.read_text(),
            "Guest power off exited QEMU",
        )
    raw = bytearray(disk.read_bytes())
    check(
        raw[:512] == blank[:512] and raw[321 * 512 :] == blank[321 * 512 :],
        "Disk label and unused sectors were preserved",
    )
    raw[2 * 512 + 80] ^= 1
    disk.write_bytes(raw)
    with VM(qemu, tmp, "fallback", disk) as vm:
        check(
            "mounted generation 3" in vm.log.read_text(),
            "Corrupted latest bank rolled back to previous valid generation",
        )
        vm.key("f2")
        vm.key("down")
        vm.key("down")
        vm.key("down")
        vm.key("ret")
        vm.shot("recovered")
        check(
            vm.has_text(309, 177, "demo.txt", 3, 0xF0F6FF), "File picker reopened a recovered note"
        )
    raw[162 * 512 + 80] ^= 1
    disk.write_bytes(raw)
    with VM(qemu, tmp, "damaged", disk) as vm:
        vm.key("f4")
        vm.submit("write test.txt refuse")
        check(
            "damaged, read-only" in vm.log.read_text() and disk.read_bytes() == raw,
            "Two corrupt banks made the filesystem read only",
        )
    disk.write_bytes(bytes(len(blank)))
    with VM(qemu, tmp, "unlabelled", disk) as vm:
        vm.key("f4")
        vm.submit("write ram.txt temporary")
        check(
            "RAM session" in vm.log.read_text() and disk.read_bytes() == bytes(len(blank)),
            "Unlabelled disk was left unchanged",
        )
    with VM(qemu, tmp, "live", None, 64) as vm:
        check("RAM session" in vm.log.read_text(), "Live ISO booted without a disk with 64 MiB RAM")
        vm.key("f1")
        vm.type("calc")
        vm.key("ret")
        vm.type("12")
        vm.key("shift-equal")
        vm.key("3")
        vm.key("ret")
        vm.shot("calc")

        # Right-aligned display. Layout is measured from the same font metrics.
        def display_matches(expected):
            start = 802 - sum(
                FONT[struct.unpack_from("<I", FONT, (5 * 95 + ord(c) - 32) * 8)[0]]
                for c in expected
            )
            return vm.has_text(start, 187, expected, 5, 0x12213A)

        check(display_matches("15"), "App search opened Calculator and 12 + 3 produced 15")
        check(
            "ELF Calculator ready in ring 3" in vm.log.read_text() and display_matches("15"),
            "Calculator started a separate process and passed its denied-call checks",
        )
        vm.key("slash")
        vm.key("0")
        vm.key("ret")
        vm.shot("undefined")
        check(display_matches("Undefined"), "Division by zero displayed an error")
        vm.type("c27.5")
        vm.key("slash")
        vm.key("2")
        vm.key("ret")
        vm.shot("fraction")
        check(display_matches("13.75"), "Calculator recovered and returned a fractional result")
        vm.key("f4")
        vm.submit("write one.txt one")
        vm.submit("append one.txt two")
        vm.submit("cat one.txt")
        vm.shot("ramread")
        check(
            vm.has_text(326, 294, "one", 6, 0xDCE7F9) and vm.has_text(326, 314, "two", 6, 0xDCE7F9),
            "RAM filesystem write, append and read succeeded",
        )
        vm.submit("rm one.txt")
        vm.submit("cat one.txt")
        vm.shot("delete")
        check(vm.has_text(326, 394, "File not found", 6, 0xDCE7F9), "Deletion removed the document")
    disk.write_bytes(blank)
    with VM(qemu, tmp, "slow-disk", disk, throttle=True) as vm:
        vm.key("f7")
        for generation in range(1, 5):
            vm.key("d")
            vm.wait_for("committed generation " + str(generation))
        log = vm.log.read_text()
        check(
            "I/O error" not in log and "timeout" not in log,
            "Four settings commits completed with deliberately throttled disk writes",
        )
    print(len(checks), "checks passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--qemu", default="qemu-system-x86_64")
    parser.add_argument(
        "--output", type=Path, help="Keep scratch VM disks, logs and PPM captures here"
    )
    args = parser.parse_args()
    if args.output:
        if args.output.exists():
            parser.error("Choose a new, unused output directory for the disposable disk images")
        args.output.mkdir(parents=True)
        test(args.qemu, args.output.resolve())
    else:
        with TemporaryDirectory() as folder:
            test(args.qemu, Path(folder))
