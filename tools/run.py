#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Start Aster in an isolated x86-64 QEMU VM. Existing data disks are preserved."""
import argparse
from contextlib import contextmanager, ExitStack
import os
from pathlib import Path
import shutil
import stat
import subprocess
import sys
from tempfile import NamedTemporaryFile, TemporaryDirectory
import time

import builds
import home
import media as media_library
import secure
from reader_lab import fixture

MEDIA = Path(__file__).resolve().parent.parent / "media"


def regular(path, writable=False):
    # Never turn a path to a physical device into a guest drive. A writable
    # alias could also change the blank template, so reject hard links too.
    info = path.lstat()
    if not stat.S_ISREG(info.st_mode) or (writable and info.st_nlink != 1):
        raise ValueError(f"Expected a regular, unlinked disk image at {path}")
    return info.st_size


def labelled(path, sizes, writable=False):
    label = sizes.get(regular(path, writable))
    with path.open("rb") as f:
        if not label or f.read(len(label)) != label:
            raise ValueError(f"Unknown disk size or label at {path}. Original kept unchanged.")


def isolated_lock_file(folder):
    """Open only a regular, single-link lock file and validate its identity."""
    path = folder / ".aster.lock"
    try:
        regular(path, writable=True)
    except FileNotFoundError:
        pass
    # No-follow and nonblocking flags are available on POSIX. Check the opened
    # descriptor and the current path as well, including on Windows.
    flags = os.O_RDWR | os.O_CREAT
    flags |= getattr(os, "O_NOFOLLOW", 0) | getattr(os, "O_NONBLOCK", 0)
    flags |= getattr(os, "O_BINARY", 0)
    fd = os.open(path, flags, 0o600)
    try:
        opened = os.fstat(fd)
        current = path.lstat()
        if (not stat.S_ISREG(opened.st_mode) or opened.st_nlink != 1
                or not stat.S_ISREG(current.st_mode) or current.st_nlink != 1
                or not os.path.samestat(opened, current)):
            raise ValueError(f"Expected an unchanged, unlinked regular lock file at {path}")
        f = os.fdopen(fd, "r+b")
    except BaseException:
        os.close(fd)
        raise
    return f


@contextmanager
def state_lock(folder):
    """One launcher per state folder; the kernel releases the lock on exit."""
    with isolated_lock_file(folder) as f:
        if os.fstat(f.fileno()).st_size == 0:
            f.write(b"\0")
            f.flush()
        f.seek(0)
        try:
            if sys.platform == "win32":
                import msvcrt
                msvcrt.locking(f.fileno(), msvcrt.LK_NBLCK, 1)
            else:
                import fcntl
                fcntl.flock(f.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError as exc:
            raise ValueError(f"Could not lock {folder}; close any other Aster instance using it") from exc
        yield


def publish_state(template, destination):
    """Install a complete image without ever replacing an existing entry."""
    try:
        if os.name == "nt":
            # Windows rename fails if the destination is already present.
            os.rename(template, destination)
        else:
            # POSIX rename can replace a file, so publish by exclusive link.
            os.link(template, destination)
            template.unlink()
    except FileExistsError as exc:
        raise ValueError(f"State appeared during initialization; keeping {destination}") from exc


def state_disk(folder, name, template, sizes):
    """Requires the caller to hold state_lock for this folder."""
    path = folder / (name + ".disk")
    if not os.path.lexists(path):
        labelled(template, sizes)
        temp = None
        try:
            with NamedTemporaryFile(prefix=".aster-state-", dir=folder, delete=False) as dst:
                temp = Path(dst.name)
                with template.open("rb") as src:
                    shutil.copyfileobj(src, dst, 1024 * 1024)
                dst.flush()
                os.fsync(dst.fileno())
            labelled(temp, sizes, writable=True)
            publish_state(temp, path)
            if sys.platform == "linux":
                fd = os.open(folder, os.O_RDONLY | os.O_DIRECTORY)
                try:
                    os.fsync(fd)
                finally:
                    os.close(fd)
            print(f"Created {path}")
        finally:
            if temp is not None:
                temp.unlink(missing_ok=True)
    labelled(path, sizes, writable=True)
    return path

def escape(path):
    return str(path.absolute()).replace(",", ",,")


def virtio(path, name, readonly):
    regular(path, writable=not readonly)
    spec = f"if=none,id={name},format=raw,file={escape(path)}"
    return ["-drive", spec + (",readonly=on" if readonly else ""),
            "-device", f"virtio-blk-pci,drive={name},disable-modern=on"]


def find_ovmf(folder):
    locations = [folder] if folder else [Path(x) for x in (
        "/usr/share/OVMF", "/usr/share/edk2/ovmf", "/usr/share/edk2/x64", "/usr/share/ovmf")]
    for directory in locations:
        for suffix in ("_4M", ""):
            code = directory / f"OVMF_CODE{suffix}.fd"
            template = directory / f"OVMF_VARS{suffix}.fd"
            if code.is_file() and template.is_file():
                return code, template
    raise ValueError("Pass --ovmf DIR containing a matched OVMF_CODE and OVMF_VARS pair")


def qemu_program(value):
    if value:
        return value
    exe = shutil.which("qemu-system-x86_64")
    if exe:
        return exe
    if sys.platform == "win32":
        for var in ("ProgramW6432", "ProgramFiles"):
            base = os.getenv(var)
            if base:
                path = Path(base) / "qemu" / "qemu-system-x86_64.exe"
                if path.is_file():
                    return str(path)
    raise ValueError("Install qemu-system-x86_64 or specify --qemu PATH")


def launch(args, tmp, reader_flags=()):
    with ExitStack() as locks:
        return launch_locked(args, tmp, reader_flags, locks)


def launch_locked(args, tmp, reader_flags, locks):
    if args.secure:
        args.uefi = True
    memory = args.ram if args.ram is not None else (192 if args.lite else 1024)
    if not 96 <= memory <= 3072:
        raise ValueError("Choose 96 to 3072 MiB of guest RAM")
    accel = args.accel
    if accel == "auto":
        accel = "kvm" if not args.secure and sys.platform == "linux" and os.access("/dev/kvm", os.R_OK | os.W_OK) else "tcg"
    media = args.media.absolute()
    state = tmp if args.check else (args.state or media).absolute()
    machine = "q35,smm=on" if args.secure else "q35" if args.uefi else "pc"
    command = [qemu_program(args.qemu), "-name", "Aster 12", "-machine", machine,
               "-accel", accel, "-m", str(memory), "-smp", "1", "-vga", "std", "-nic", "none",
               "-rtc", "base=localtime", "-device", "virtio-rng-pci,disable-modern=on"]
    command.extend(reader_flags)
    command += ["-cpu", args.cpu or ("host" if accel == "kvm" else "max")]
    required = ["Aster desktop ready", "security: entropy source available",
                "PASS: kernel and user page permissions", "pack: checked application catalog"]
    if reader_flags:
        required += ["network: isolated Aster lab NIC ready"]
    if args.uefi:
        code, template = find_ovmf(args.ovmf)
        var_file = tmp / "NVRAM.fd"
        if args.secure:
            trusted = args.secure_dir or media / "Secure"
            image = trusted / secure.STICK
            cert = trusted / secure.CERT
            regular(cert)
            code = code.parent / "OVMF_CODE_4M.secboot.fd"
            template = code.parent / "OVMF_VARS_4M.fd"
            regular(code)
            regular(template)
            secure.variables(template, cert, var_file)
            command += ["-global", "driver=cfi.pflash01,property=secure,value=on"]
            required += ["UEFI reports Secure Boot active"]
        else:
            image = media / "Aster12-UEFI.img"
            shutil.copyfile(template, var_file)
        regular(image)
        command += ["-drive", "if=pflash,format=raw,readonly=on,file=" + escape(code),
                    "-drive", "if=pflash,format=raw,file=" + escape(var_file),
                    "-device", "qemu-xhci",
                    "-drive", "if=none,id=stick,format=raw,readonly=on,file=" + escape(image),
                    "-device", "usb-storage,drive=stick,bootindex=1"]
    else:
        iso = media / "Aster12.iso"
        regular(iso)
        command += ["-boot", "order=d", "-drive",
                    "if=ide,index=2,media=cdrom,format=raw,readonly=on,file=" + escape(iso)]
    programs = args.programs or media / "Programs.disk"
    if args.library:
        media_library.validate(args.library)
        command += virtio(args.library, "library", True)
        required.append("virtio: read-only media library")
    if not args.no_programs and (args.programs or programs.exists()):
        size = regular(programs)
        with programs.open("rb") as stream:
            if not 512 <= size <= 128 << 20 or size % 512 or stream.read(8) != b"ASTAPP01":
                raise ValueError(f"Invalid application disk at {programs}")
        command += virtio(programs, "programs", True)
        required.append("apps: verified Ed25519 catalog")
    if not args.live:
        state.mkdir(mode=0o700, parents=True, exist_ok=True)
        if state.is_symlink():
            raise ValueError("Specify the actual folder for writable disks")
        locks.enter_context(state_lock(state))
        disks = (
            ("Home", media / "Workspace.disk", {home.V1: home.label(1), home.V2: home.label(2)}),
            ("Builds", media / "EmptyBuilds.disk", {builds.SIZE: builds.LABEL}),
        )
        for name, template, sizes in disks:
            existing = state / (name + ".disk")
            present = os.path.lexists(existing)
            labelled(existing if present else template, sizes, writable=present)
        home_path, builds_path = (state_disk(state, *disk) for disk in disks)
        command += virtio(home_path, "home", False) + virtio(builds_path, "builds", False)
        required += ["store: mounted generation", "builds: mounted generation"]
    else:
        print("Live mode. Files and changes are temporary.")
    if not args.lite and (media / "Tools.disk").exists():
        command += virtio(media / "Tools.disk", "tools", True)
        required.append("virtio: checked read-only tools")
        if memory < 768:
            print("Use at least 768 MiB for large compiler jobs or Rust.")
    elif not args.lite:
        print("Tools.disk missing. GCC, C++ and Rust compilation are unavailable.")
    print(f"Aster 12   {'UEFI' if args.uefi else 'BIOS'}   {memory} MiB   {accel}", flush=True)
    if args.check:
        return check_boot(command, tmp / "boot.log", required)
    command += ["-serial", "stdio" if args.serial else "none", "-monitor", "none"]
    print("F3 opens Code. F4 opens Terminal. F12 opens the power menu. Ctrl+Alt+G releases input.",
          flush=True)
    return subprocess.call(command)


def check_boot(command, log, required):
    command += ["-display", "none", "-serial", "file:" + str(log), "-monitor", "none"]
    start = time.monotonic()
    proc = subprocess.Popen(command)
    try:
        serial = ""
        while time.monotonic() - start < 45 and proc.poll() is None:
            if log.exists():
                serial = log.read_text(errors="replace")
                if "PANIC" in serial or "Aster desktop ready" in serial:
                    break
            time.sleep(.05)
        print(serial, end="")
        missing = [s for s in required if s not in serial]
        if missing or "PANIC" in serial or proc.poll() is not None:
            raise ValueError("Boot check failed. Missing " + ", ".join(missing))
        print(f"Boot check passed in {time.monotonic()-start:.2f} s with disposable data disks.")
        return 0
    finally:
        if proc.poll() is None:
            proc.terminate()
            try:
                proc.wait(5)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--uefi", action="store_true", help="boot the UEFI image via OVMF and USB")
    p.add_argument("--secure", action="store_true",
                   help="boot a signed test image with fresh VM-only OVMF trust (requires virt-fw-vars)")
    p.add_argument("--secure-dir", type=Path, help="alternate signed VM directory for --secure")
    p.add_argument("--cpu", help="QEMU CPU model (default max in TCG, host in KVM)")
    p.add_argument("--ovmf", type=Path, default=os.getenv("OVMF_DIR"))
    p.add_argument("--live", action="store_true", help="skip writable disks")
    p.add_argument("--lite", action="store_true", help="omit Tools.disk, default to 192 MiB")
    apps = p.add_mutually_exclusive_group()
    apps.add_argument("--no-programs", action="store_true", help="skip the signed Programs.disk")
    apps.add_argument("--programs", type=Path, help="attach a specific signed application disk")
    library = p.add_mutually_exclusive_group()
    library.add_argument("--library", type=Path, help="attach a read-only disk from tools/media.py")
    library.add_argument("--web-media", action="append", default=[], metavar="HTTPS_URL",
                         help="import a trusted direct HTTPS picture or clip at startup (repeat up to 8 times)")
    p.add_argument("--ram", type=int, help="guest memory in MiB (default 1024)")
    p.add_argument("--media", type=Path, default=MEDIA, help="boot image and disk template directory")
    p.add_argument("--state", type=Path, help="folder for Home.disk and Builds.disk (default media)")
    p.add_argument("--accel", choices=("auto", "tcg", "kvm"), default="auto")
    p.add_argument("--qemu", default=os.getenv("QEMU"))
    network = p.add_mutually_exclusive_group()
    network.add_argument("--web-page", action="append", default=[], metavar="HTTPS_URL",
                         help="enable host-assisted reading for this exact URL (repeat up to 8 times)")
    network.add_argument("--reader-lab", action="store_true", help="enable only the private Reader HTTP fixture")
    p.add_argument("--serial", action="store_true", help="print Aster serial diagnostics")
    p.add_argument("--check", action="store_true",
                   help="boot headlessly with disposable state and check the serial log")
    args = p.parse_args()
    try:
        with TemporaryDirectory(prefix="aster12-") as tmp:
            if args.web_page:
                from web_pages import WebPages
                WebPages(args.web_page)  # Reject invalid options before fetching any media.
            if args.web_media:
                import web_media
                print("Preparing temporary read-only media from selected URLs...", flush=True)
                args.library = web_media.prepare(args.web_media, Path(tmp))
            if args.reader_lab or args.web_page:
                with fixture(qemu_program(args.qemu), web_pages=args.web_page) as flags:
                    return launch(args, Path(tmp), flags)
            return launch(args, Path(tmp))
    except (ValueError, OSError, subprocess.CalledProcessError) as e:
        print(f"Aster launcher failed. {e}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
