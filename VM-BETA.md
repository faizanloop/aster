# Aster12 0.3.2 VM beta

A source-only development beta based on Aster12 Calm Edition, itself built from
`Aster12-v0.3.1-Code-Only (1).zip` (SHA-256
`507baab678736bda4d82d240fcc18d47d33489d7e096f887195a3c06a3c3cad5`).
This is not a physical-PC installer. Use a disposable QEMU VM, with networking
off and no physical disk attached. State disks are unencrypted test files.
Neither the ZIP nor the build scripts write to a physical disk.

## Build

Use x86-64 Linux, GCC/G++, GNU binutils, Rust (for the **host-built** SDK sample),
Python 3.12+, Pillow, DejaVu fonts, curl, make, perl, and Node.js/npm. QEMU x86-64
and matched OVMF CODE/VARS files are required for the tests. This VM beta does not
require the missing full Developer Tools disk.

```sh
python3 tools/fetch_vm_beta_sources.py --ports
python3 tools/make_preview_atlas.py
bash tools/build_cpython_port.sh
bash tools/build_quickjs_port.sh
bash tools/build_tinycc_port.sh
(cd ports/react && npm ci --ignore-scripts && sh bundle.sh)
bash tools/build_vm_beta.sh --cpython --dev
```

If the machine has limited resources, use `PORT_JOBS=2` and `JOBS=2`.
The fetcher checks pinned hashes. The beta's TinyCC uses an explicit upstream
revision, distinct from the missing generic archive expected by the full
edition. Read the corresponding dependency licenses. No vendor archives,
compiled files, firmware blobs, disk images, private keys, or node_modules
are included in this source ZIP. The seven CPython source archives are
approximately 81 MB in total; clients do not need to fetch them just to read
or inspect the project. Use `bash tools/build_vm_beta.sh` for the lean
MicroPython and prebuilt SDK profile, after preparing the base dependencies
and atlas.

Boot using new state directories; leave existing VM state untouched until
you have backed it up, and do not use real data in a beta:

```sh
python3 tools/run.py --media media/beta --state ./aster-beta-state --lite --ram 256
python3 tools/run.py --media media/beta --state ./aster-beta-state --lite --ram 256 --uefi
```

F3 opens Code; F4 opens the Terminal; F7 opens Appearance; F12 opens the power
menu. Run `tools` in the guest to see installed runtimes. The guest compiler
uses the VM's Builds disk for saved apps; the default source-only archive does
not contain a pre-created disk. Home and Builds blank templates are generated
with the boot images.

## Reproduce the release checks

```sh
python3 tests/test_app_input.py
python3 tests/test_beta_launcher.py
python3 tests/vm_beta.py --cpython --dev --ovmf /usr/share/OVMF --output ./beta-evidence
```

For the Secure Boot lab only, install `sbsign`, `sbverify`, and `virt-fw-vars`.
Run `python3 tests/secure_boot.py --media media/beta --evidence ./secure-evidence`.
Use `--micropython` for a build without CPython. The test generates and deletes
a disposable signing identity; do not use it in physical firmware.

## Scope

Kernel features, firmware support, sandboxing and source-package tools are not
a substitute for a security audit. This beta is for disposable virtual machines.
No physical install, network stack, encrypted storage, pip compatibility,
or broad hardware certification is claimed. Rust and C++ SDK examples built
on the host run in Aster; this does not imply `rustc` or `g++` works inside
the guest. The optional GNU/Rust developer toolchain still needs its separately
pinned source set and a rebuilt, anchored read-only Tools disk. The Java
runtime was not part of this validation. See TESTED.txt for the tests that
actually passed rather than assuming every available test was run.

## Changes relative to Calm Edition

Calm Edition source ZIP SHA-256: `6b46bc7236beab0393a1cf1e294d9b2b2973fdd9332f1da8ee980ed186814bcf`.

Updated: include/abi.h, kernel/main.c, ports/python.sh, tests/secure_boot.py, tests/smoke.py, tools/run.py, user/shell.c, user/workbench.c.

Added: VM-BETA.md, TESTED.txt, ports/PYTHON-SHA256SUMS, tools/build_vm_beta.sh, tools/build_cpython_port.sh, tools/build_quickjs_port.sh, tools/build_tinycc_port.sh, tools/fetch_vm_beta_sources.py, tests/vm_beta.py, tests/test_beta_launcher.py.

No original first-party code deleted. The earlier readme supplements, bundled third-party archives, and generated atlas are intentionally left out of this code-only ZIP.
