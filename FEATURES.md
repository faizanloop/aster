# What Aster12 Workshop can do

| Feature | Status | What that means |
|---|---|---|
| x86-64 kernel and desktop | VM-tested | Aster boots its own kernel under QEMU with BIOS and UEFI. There is no Linux kernel in the guest. |
| Local web documents | VM-tested | Open Home HTML files, render a small CSS subset, follow local links, go Back and Reload. No DOM script execution. |
| Editor, Terminal, desktop preferences | VM-tested | Run code in the editor or terminal. Matte palettes and light/dark windows persist on Home. Optional high contrast lasts until reboot. |
| MicroPython, CPython | VM-tested | MicroPython in Core. CPython in Developer. The ports are not a guarantee that arbitrary Python packages or native wheels work. |
| JavaScript, TypeScript, React | VM-tested samples | QuickJS terminal execution, TypeScript transformation and static React rendering in Studio/Developer. Not a web-browser JavaScript engine. |
| C compiler | VM-tested in Aster | TinyCC builds a supported C program inside the guest, saves it on Builds, and can run it after reboot. |
| Rust and C++ | VM-tested SDK binaries | Compile an SDK example on the build host, then run it on Aster. The guest compiler toolchains are not shipped. |
| Storage and recovery | VM-tested on disposable disks | Home persistence and appearance reset were rechecked. The full draft-recovery matrix was run on 0.4.0. Home is not encrypted. |
| Session lock | VM-tested | Optional passphrase for the current boot. F8 sets it and relocks after unlock; no persistent user accounts or disk encryption. |
| [Execution policy](docs/EXECUTION.md) | Development branch | The loader checks the full ELF program table. Code stays non-writable and data stays non-executable. The guest reports a reason after a controlled program stop. |
| [Signed applications](docs/APPS.md) | Development branch | Build with an owner public key. Inspect, sign, update or remove SDK apps on the host. Start a console or window app from the signed read-only disk. |
| [Web pages](docs/WEB.md) | Host-assisted | Networking is off by default. The optional Reader link serves text from up to eight operator-selected HTTPS URLs or a separate private HTTP fixture. The host handles TLS. |
| [Media library](docs/MEDIA.md) | Host-assisted | Import local files or trusted direct HTTPS files before boot. View pictures and play, pause and seek silent clips in the native guest. No streaming or automatic subresource fetches. |
| Persistent sign-in, public browsing, production hardware support | Not supported | No persistent password accounts, public web/TLS stack, hardware-install certification or production security audit. |

See [development checks](docs/VERIFICATION.md) for current evidence and [TESTED.txt](TESTED.txt) for the older 0.4.2 release. Build-time dependencies run on the host; Aster does not run a second OS to execute the guest applications.

## Measuring the frame allocator

The next-fit allocator scans the bitmap one 64-frame word at a time without changing frame selection, pool limits, or page zeroing. To compare the old scan with the new one on the same near-full bitmap:

```sh
gcc -O2 -std=c11 tests/frame_scan.c -o /tmp/aster-frame-scan
/tmp/aster-frame-scan --bench
```

This measures bitmap search alone, not application startup, guest execution time, or boot speed. Do not compare raw times across different machines.
