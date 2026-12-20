# Workshop development checks

These results cover the Reader, execution and signed app changes after 0.4.2. [TESTED.txt](../TESTED.txt) describes earlier builds. This development check uses disposable virtual machines. It does not establish physical hardware support, Secure Boot, disk encryption or safety for untrusted code.

## Run the checks

Use the [build dependencies](../README.md#build-and-boot) on x86-64 Linux. Install FFmpeg with the `fd` protocol to include real MP4 and GIF conversion tests. Use a fresh directory for each evidence run. The commands below assume the standard Debian OVMF location with the 4 MiB firmware files.

```sh
export OVMF_DIR=/usr/share/OVMF
python3 -m unittest discover -s tests -p 'test_*.py'
bash tools/workshop.sh core
bash tools/verify_workshop.sh core ./core-evidence
python3 tests/session_guest.py --media media/workshop-core --ovmf "$OVMF_DIR" --output ./lock-evidence
python3 tests/files_guest.py --media media/workshop-core --output ./files-bios
python3 tests/files_guest.py --media media/workshop-core --ovmf "$OVMF_DIR" --output ./files-uefi
```

For the complete build and verification sequence in a Git checkout, run `bash tools/check_profile.sh core`, `bash tools/check_profile.sh studio` and `bash tools/check_profile.sh developer` in separate fresh checkouts. The build downloads dependencies. The default guest tests use local fixtures and need no public pages.

## Separate opt-in checks

For signed apps, first create the owner build and the two-app disk in [APPS.md](APPS.md). For the live page test, the host needs internet access to example.com and www.iana.org. The [web guide](WEB.md) also gives direct image and video URLs to try.

```sh
python3 tests/signed_apps_guest.py --media media/workshop-core-owner \
  --programs "$HOME/aster-owner/both.disk" --stock media/workshop-core \
  --ovmf "$OVMF_DIR" --output ./signed-evidence
python3 tests/reader_media_guest.py --media media/workshop-core \
  --live-web --output ./live-evidence
```

## Local results

The local run used Debian 13 x86-64, GCC 14.2, Rust 1.85.1, Python 3.12.14, FFmpeg 7.1.5 and QEMU 10.0.13 with TCG, SeaBIOS and OVMF 2025.02. The three profiles shared a working tree with the pinned ports built locally.

| Scope | Observed behavior |
|---|---|
| Host | All 93 tests passed, including ELF validation, permissions, signed disk changes, conversion and HTTPS constraints. |
| Core, Studio and Developer | BIOS and UEFI booted. Reader, runtime, session lock and Files workflows passed. The lock refused to arm without entropy. Files restored eight deleted entries and retained both duplicate copies. |
| Studio and Developer | Compiled guest programs exercised mapping restrictions and fault handling. A follow-up job succeeded and the disposable Home disk stayed unchanged. |
| Core with a temporary owner key | Words and Orbit launched under BIOS and UEFI. A stock BIOS build rejected the same disk and could still run a built-in command. |
| Core Reader | Offline fixtures checked visible pixels, pause, seek, replay, a damaged media index, page scrolling, history, reload and an unexpected address. Live checks displayed Example Domain and IANA. A UEFI session displayed a project PNG and played the 50-frame MDN flower clip through its final frame. |

The optional Rust Tools disk was outside the guest run. The runtime mapping exception for this toolchain has host test coverage only. These tests cover specific behaviors and are not an independent security audit.

### Local image SHA-256 values

These identify the tested images. Local tool versions and build inputs can change the bytes. The source archive contains no boot images or test keys.

```text
ab3bed61ac2283ce5229e0760220988d68cb3e5d01e07ae846943778a5aef3d5  media/workshop-core/Aster12.iso
c01995a6177f2a90a45ec311d88989a27b171971e4d868869cbfc96c584f7729  media/workshop-core/Aster12-UEFI.img
20935280fbcd0fe9994cd117c3177d7bb9abf8bca508ef2a63ea75e6e3181015  media/workshop-studio/Aster12.iso
cb84be3178bd8d2bddfcaf4d2b2dc01aa2f75b79ae293539ec31775505519ac7  media/workshop-studio/Aster12-UEFI.img
c739d820078da6e2af6c0db953e9e93ecbcaa9c2ef1922f469bdb5a1e62257f8  media/workshop-developer/Aster12.iso
8fe0c8718566c001d770eed9bac381d5eb21ead075015d8fd1cdb7f595793f18  media/workshop-developer/Aster12-UEFI.img
```
