# SPDX-License-Identifier: GPL-2.0-only
"""Black-box application installation, GUI, privilege and loader checks."""
from pathlib import Path
from tempfile import TemporaryDirectory
import argparse
import hashlib
import json
import shutil
import struct
import subprocess
import sys
import time

from guest import Guest, check, disk_args, firmware
from smoke import ROOT, MEDIA, ISO, checks
sys.path.insert(0, str(ROOT / "tools"))
import apps
import sdk


def command(*args, fail=False):
    p = subprocess.run([str(s) for s in args], cwd=ROOT, capture_output=True, text=True)
    if (p.returncode == 0) == fail:
        raise AssertionError(f"{args} returned {p.returncode}\n{p.stdout}\n{p.stderr}")
    return p.stdout


def tools(name, *args, **kwargs):
    return command(sys.executable, "tools/" + name + ".py", *args, **kwargs)


def owner_image(tmp, public):
    # Install the ephemeral public key into a separate boot volume. The
    # kernel and all system programs are identical to the release build.
    shutil.copyfile(ROOT / "build/kernel.bin", tmp / "kernel.bin")
    tools("pack", "build/ports/tree", tmp / "Apps.pack",
          "--key", "ports/trust/preview.pub", "--owner", public)
    options = ["--build-dir", tmp, "--out", tmp]
    k = tools("disk", *options, "--chunks").strip()
    p = tools("disk", *options, "--pack-chunks").strip()
    command("gcc", "-m32", "-DKERNEL_CHUNKS=" + k, "-DPACK_CHUNKS=" + p,
            "-c", "boot/boot.S", "-o", tmp / "boot.o")
    command("ld", "-m", "elf_i386", "-Ttext", "0x7c00", "--oformat", "binary",
            tmp / "boot.o", "-o", tmp / "boot.bin")
    tools("disk", *options)
    disc = tmp / "Aster12.iso"
    length = (tmp / "kernel.bin").stat().st_size
    check(disc.read_bytes()[25*2048:25*2048+length] == ISO.read_bytes()[25*2048:25*2048+length],
          "Added a public key without changing the kernel")
    return disc


def test_examples(qemu, ovmf, out):
    path = MEDIA / "Programs.disk"
    example_list = tools("apps", "list", path, "--public", "ports/trust/preview.pub")
    check(all(s in example_list for s in ("orbit", "radix", "stats", "words")), "Verified shipped app signatures")
    with Guest(qemu, out, "apps-uefi", firmware=firmware(ovmf),
               extra=disk_args(path, "programs", True), ram=256) as v:
        v.wait_for("verified Ed25519 catalog, entries 4")
        v.key("f1")
        v.type_text("orbit")
        v.save("apps-search")
        v.key("ret")
        v.wait_for("ELF /apps/orbit ready in ring 3")
        v.expect("orbit", "Orbit fractal explorer", color=0xf2f6ff, font=2)

        def capture():
            # Offset from the center of the terminal's owned drawing area.
            x = (v.w-480)//2
            y = (v.h-272)//2
            return b"".join(v.data[3*(j*v.w+x):3*(j*v.w+x+480)] for j in range(y, y+238))
        before = capture()
        v.key("c", 0.6)
        v.save("orbit-color")
        after = capture()
        check(sum(a != b for a,b in zip(before, after)) > 50000, "Graphical application responded to the palette key")
        v.click(v.w//2-103, v.h//2-36)
        time.sleep(0.55)
        v.save("orbit-zoom")
        check(sum(a != b for a,b in zip(after, capture())) > 50000, "Compositor delivered click and new view")
        v.key("q")
        v.mouse(1170, 585)
        v.done(0)
        v.expect("orbit-closed", "Orbit frames drawn = 3")
        v.run("exec radix 123", "123 = 0x7B = 0b1111011", "native-rust")
        v.run("exec words this is a fine day", "Words = 5   Letters = 14   Longest = 4", "native-c")
        v.run("exec stats 3 4 5", "Mean = 4   Std dev = 0.8165", "hosted-stats")
        v.run("exec stats 3 nothing", "Expected a finite number", "hosted-invalid-input", 1)
        v.poweroff()


def test_owner(qemu, out, tmp):
    private, public = tmp / "owner.key", tmp / "owner.pub"
    tools("apps", "keygen", private, public)
    check(private.stat().st_mode & 0o077 == 0, "Owner private key is not group-readable or world-readable")
    tools("apps", "keygen", private, public, fail=True)
    image = owner_image(tmp, public)
    digest = hashlib.sha256(image.read_bytes()).digest()

    def write_manifest(name, version="1", abi="native-v2"):
        manifest = tmp / (name + ".json")
        manifest.write_text(json.dumps(dict(name=name, title="Test " + name, version=version,
                            summary="Temporary SDK test", abi=abi, file=name+".elf")), encoding="ascii")
        return manifest

    def build(name, source, suffix=".c", version="1", abi="native-v2"):
        path = tmp / (name + suffix)
        path.write_text(source, encoding="ascii")
        sdk.build(path, tmp / (name+".elf"))
        return write_manifest(name, version, abi)

    def op(action, *inputs, fail=False):
        dest = tmp / (action + ".disk")
        tools("apps", action, *inputs, "--key", private, "--out", dest, fail=fail)
        return dest

    src = """#include "aster.h"
int app_main(){
    const int n=aster_integer(0);
    if(n<0)return 1;
    unsigned long total=0;
    for(int i=1;i<=n;i++)total+=i;
    aster_text("Sum = ");aster_uint(total);return 0;
}
"""
    program = build("total", src, ".cpp")
    initial = op("create", program)
    raw = initial.read_bytes()
    op("create", program, fail=True)
    check(initial.read_bytes() == raw, "Refused to replace an existing disk")
    home = tmp / "Home.disk"
    home.write_bytes((MEDIA / "Workspace.disk").read_bytes())

    def guest(name, path, boot=image):
        return Guest(qemu, out, name, iso=boot, extra=disk_args(path, "programs", True), home=home)

    def rejected(name, path, reason, error="Application not found", boot=image):
        with guest(name, path, boot) as v:
            v.key("f4")
            v.run("exec total 135", error, name, 1)
            v.wait_for(reason)
            v.run("js console.log(37*61)", "2257", name+"-after")

    rejected("untrusted-owner", initial, "untrusted signer", boot=ISO)
    for name, pos, why, message in [
        ("bad-signature", 96, "invalid Ed25519 signature", "Application not found"),
        ("bad-index", 523, "damaged application catalog", "Application not found"),
        ("bad-executable", 4096+80, "invalid SHA-256", "file checksum failed"),
    ]:
        data = bytearray(raw)
        data[pos] ^= 8
        damaged = tmp / (name + ".disk")
        damaged.write_bytes(data)
        tools("apps", "list", damaged, "--public", public, fail=True)
        rejected(name, damaged, why, message)

    with guest("first-version", initial) as v:
        v.key("f4")
        v.run("exec total 135", "Sum = 9180", "sdk-first-version")
    restricted = build("restricted", """#include "aster.h"
int app_main(void) {
    AsterEvent ev;
    if(aster_event(&ev)!=-6 || aster_wait(1)!=-6)return 1;
    aster_text("No window grant");return 0;
}
""", abi="native-v1")
    stop = build("stop", 'int app_main(void){__builtin_trap();}')
    # Signed files still have to meet the kernel ELF policy.
    bad = bytearray((tmp / "total.elf").read_bytes())
    phoff = struct.unpack_from("<Q", bad, 32)[0]
    struct.pack_into("<I", bad, phoff+4, 7)
    (tmp / "wx.elf").write_bytes(bad)
    malformed = write_manifest("wx")
    installed = op("install", initial, restricted, stop, malformed)
    newer = build("total", src.replace("total+=i;", "total+=i*i;").replace("Sum =", "Sum squares ="),
                  ".cpp", version="2")
    updated = op("update", installed, newer)
    with guest("second-version", updated) as v:
        v.key("f4")
        v.run("exec total 25", "Sum squares = 5525", "sdk-second-version")
        v.run("exec restricted", "No window grant", "sdk-grants")
        v.run("exec wx", "Cannot load this ELF", "sdk-wx-denial", 1)
        v.run("exec stop", "Program stopped", "sdk-invalid-instruction", 3)
        v.wait_for("user trap 6")
        v.run("exec total 20", "Sum squares = 2870", "sdk-after-trap")
    removed = op("uninstall", updated, "total", "wx", "stop")
    with guest("after-uninstall", removed) as v:
        v.key("f4")
        v.run("exec total 100", "Application not found", "sdk-removed", 1)
        v.run("exec restricted", "No window grant", "sdk-other-preserved")
        v.poweroff()
    check(digest == hashlib.sha256(image.read_bytes()).digest(), "Install, update and removal left the boot image unchanged")
    check(home.read_bytes() == (MEDIA / "Workspace.disk").read_bytes(), "App launches left Home unchanged")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--qemu", default="qemu-system-x86_64")
    p.add_argument("--ovmf", default=Path("/usr/share/OVMF"), type=Path)
    p.add_argument("--evidence", type=Path)
    opt = p.parse_args()
    with TemporaryDirectory() as d:
        out = (opt.evidence or (Path(d) / "evidence")).resolve()
        out.mkdir(parents=True, exist_ok=True)
        test_examples(opt.qemu, opt.ovmf, out)
        test_owner(opt.qemu, out, Path(d))
    print(len(checks), "checks passed")
