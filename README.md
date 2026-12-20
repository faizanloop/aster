# Aster12 OS · Workshop

[![Core boot workflow](https://github.com/faizanloop/aster/actions/workflows/boot-images.yml/badge.svg?branch=main)](https://github.com/faizanloop/aster/actions/workflows/boot-images.yml)
[![Runtime profiles](https://github.com/faizanloop/aster/actions/workflows/developer-runtime.yml/badge.svg?branch=main)](https://github.com/faizanloop/aster/actions/workflows/developer-runtime.yml)

Aster12 is an open-source x86-64 desktop operating system with its own kernel. Boot it in QEMU, read selected HTTPS pages, view images, play short silent videos and run owner-signed apps. Studio and Developer can also compile small C programs inside the guest.

**Development branch after 0.4.2** · BIOS and UEFI · Disposable VMs only · No physical installer

[Project site](https://faizanloop.github.io/aster/) · [Build Core](#build-and-boot) · [Test a boot](CONTRIBUTING.md) · [Feature matrix](FEATURES.md) · [Release evidence](TESTED.txt) · [Safety](SECURITY.md)

![Native Aster desktop with the Welcome window over Stillwater](site/assets/scene-0.png)

*Unreleased desktop design. A host fixture draws the native UI with sample state. Compare the [Reader](site/assets/reader.png) and [Code](site/assets/code.png) QEMU captures from 0.4.1.*

## Try the new Reader and app tools

Start with [Build and boot](#build-and-boot). All three profiles support the new Reader. Normal boots stay offline. To try one public page and a short MP4, use a host with current CA certificates and FFmpeg with the `fd` input protocol.

```sh
python3 tools/run.py --media media/workshop-core --lite --live \
  --web-page 'https://example.com/' \
  --web-media 'https://interactive-examples.mdn.mozilla.net/media/cc0-videos/flower.mp4'
```

Press **F1**, type **Web** and press **Enter**, then **1** to read the page. Press **M**, pick the clip and press **Enter**. **Space** pauses or resumes playback, **Left/Right** seek and **F10** maximizes Reader. Omit the media option for a text-only session.

| Task | Where to start |
|---|---|
| [Read a page](docs/WEB.md) | The host verifies HTTPS and extracts text from up to eight exact addresses you chose at launch. Reader shows the address and supports Back and Reload. |
| [Preview local images and clips](docs/MEDIA.md) | Run `python3 tools/media.py create Library.disk photo.jpg clip.mp4`, then add `--library Library.disk` to the launcher. Search for **Media** with F1. |
| [Install and update signed apps](docs/APPS.md) | Enroll an owner public key at build time, inspect the SDK app, sign an application disk on the host and attach it with `--programs`. Search with `apps TEXT` and inspect permissions with `appinfo NAME` in Terminal. |
| [Run code and diagnose a stop](docs/EXECUTION.md) | The kernel validates ELF layouts and enforces separate code and data permissions. A stopped job reports a reason and frees the runner for another command. |

Only use trusted public files. The host converts media to a read-only library before boot. Aster has no streaming player, audio output, browser JavaScript or website sign-in. See [security and recovery](SECURITY.md) and [development checks](docs/VERIFICATION.md).

## Launcher on main

![Launcher filtered to Apps with Code selected, rendered on the host](site/assets/scene-3.png)

Press **Ctrl+K** or **F1**. Use **Tab** or **Shift+Tab** to cycle through All, Apps, Files and Actions without losing your search. Files shows every Home document when the query is empty. Use **Ctrl+U** to clear the query, **Home/End** to jump to either end, **PgUp/PgDn** to move seven rows, **Enter** to open or **Esc** to cancel.

## First experiment

After boot, press **F4** and run `app kit gcd 84 30`. Expect `gcd 6`. Run `py print(19*23)` and look for `437`. To inspect the path from source to output, start with [the C utility](sdk/workshop.c), then read [its host tests](tests/test_workshop.py) and [the guest checks](tests/vm_beta.py).

See the [release checklist](RELEASING.md) and [maintenance guide](MAINTENANCE.md) for what a passing check covers.

> **Build credit:** Maintainer Faizan Ahmed credits ChatGPT 6.3 Astra in Codex for the original Aster12 build, with further development and testing through ChatGPT Dots.

## Build and boot

Use x86-64 Linux with GCC/G++, GNU binutils, GNU Make 4.3+, Rust, Python 3.12+, Pillow, DejaVu fonts, curl, QEMU x86-64 and OVMF. App signing and its tests use OpenSSL 3. Importing clips requires FFmpeg with the `fd` protocol. This archive only contains source. It contains no keys, firmware, third-party binaries, VM disks or generated build outputs.

```sh
bash tools/workshop.sh core
python3 tools/run.py --media media/workshop-core --lite --state ./workshop-state
```

Add `--uefi --ovmf /usr/share/OVMF` to use the same virtual state under UEFI. On Windows with Python and QEMU installed, run `Run-Aster.cmd` with the same options and supply the actual Windows OVMF directory when using UEFI. The shim was not run on Windows in this release. Use `--live` to skip persistent disks and `--check` for a headless disposable boot check. Use new, local state directories, and back up existing beta disks before upgrading.

F3 opens Code, F4 Terminal, F6 Monitor, and F12 the power menu. For example:

```text
app kit help
app kit stats 24 12 36
app kit base 255
app kit words calm by default
app kit gcd 84 30
py print(19*23)
app c Aster
app cpp 5
app rust 15
```

## Languages: what actually runs where

| Capability | Native Aster profile |
|---|---|
| MicroPython | Included in the lean build |
| C, C++, Rust SDK examples | Compiled on Linux for Aster; executed as native Aster applications |
| CPython | Optional Aster port |
| JavaScript, TypeScript, React and TinyCC C compilation | Optional developer ports, not bundled binaries |
| GCC/G++, rustc in the guest | Not included in Workshop's supported build; the older experimental Tools-disk build requires separate materials |
| Java, arbitrary languages or OS executables | Not verified/supported by this release |

For QuickJS, TypeScript, React and TinyCC, run `bash tools/workshop.sh studio` (requires Node.js and npm), then select `--media media/workshop-studio`. The `developer` profile also builds CPython, requires Perl, and writes to `media/workshop-developer`. [VM-BETA.md](VM-BETA.md) documents the component build steps. Earlier releases' test results in historical documentation are not proof for this version. See **[TESTED.txt](TESTED.txt)** for what actually ran on this release.

## Download boot images from Actions

When [Test Aster12 and build boot images](https://github.com/faizanloop/aster/actions/workflows/boot-images.yml) passes on `main`, download the Core artifact from the run summary. It contains a BIOS ISO, a separate UEFI image, blank companion disks for the launcher, and SHA-256 checksums. To run the images, extract the artifact and pass its directory to `tools/run.py --media` using the commands above. CI checks the Core profile in QEMU; these are not physical-PC installers, and no production release is implied.

## Use the VM for small offline projects

Use **F1 → Files** to browse Home with the arrow keys, Page Up/Down and Home/End. Press **/**, type the start of a filename, and press **Enter** to highlight the first match; press **Enter** again to open it. **Esc** cancels the jump without changing the selection. In Reader, **O** opens the Home HTML picker; you can still type a filename, and Escape leaves the current document in place. Use **F3** for Code, **F4** for Terminal and **F8** to lock the current session. Close the VM before copying `Home.disk` and `Builds.disk` as a backup. Use a separate, user-owned state folder on a local filesystem.

This supports small offline experiments, not everyday use on a physical PC. There is no public-web browser, persistent login, Home encryption, or third-party application compatibility guarantee.

## Run the release checks

GitHub runs Core checks on pull requests and pushes to `main`. [Studio and Developer verification](https://github.com/faizanloop/aster/actions/workflows/developer-runtime.yml) covers supported CPython, QuickJS, TypeScript, React, and TinyCC examples on relevant code changes. Read the run summary for the commit you plan to use; the workflow is not a promise of arbitrary package or app compatibility.

```sh
bash tools/verify_workshop.sh core ./core-evidence
```

Use the profile you built. Set `ASTER_MEDIA` to verify a build stored in a different media directory. The verifier boots fresh guests and creates disposable state; set `QEMU` and `OVMF_DIR` if needed. It does not test or access a physical installation.

## Native Reader and appearance

Use **F1 → Reader → Enter**. **D** opens a built-in page. **O** opens a Home file ending in `.html`. **L** opens local links, **1–8** follows a link, **B** goes back and **R** reloads. For a quick test from Terminal:

```text
write page.html <style>body{background:#f2f2ed;color:#263833;padding:24px}h1{color:#165746}</style><h1>Hello Aster</h1><p>Rendered on Aster.</p>
```

For a two-page demo, follow [the example setup](NATIVE-WEB.md#try-the-two-page-example). The Reader uses its own small C renderer in Aster's desktop process. [NATIVE-WEB.md](NATIVE-WEB.md) lists the supported HTML/CSS subset and its limits. The separate [isolated HTTP fixture](NETWORK-LAB.md) is retained for local networking tests. Neither mode is a public browser.

**F7** opens Appearance. Use **1–3** for the three landscape wallpapers, **L/D** for light/dark windows, and **0** to reset appearance without touching files. Press **C** or use the Appearance button for session-only high contrast; reboot returns to Standard. No background animations.

## Session lock and public project site

Press **F8** to set and confirm a temporary passphrase. It locks this session, not the machine across reboots. See [SESSION-LOCK.md](SESSION-LOCK.md). The separate [project website](SITE.md) is ready to build and publish through GitHub Pages. See [the community rules](CODE_OF_CONDUCT.md) before contributing.

## Security boundary

The launcher defaults to networking off, labels/preflights the virtual disks, and takes an OS-backed lock for the lifetime of a launch. The local Reader does not execute embedded scripts or load remote resources. Aster still boots a single desktop without an account password. The optional in-session lock does not encrypt Home or protect it from the host. [General web browsing remains a roadmap item](BROWSER-ROADMAP.md). The optional HTTPS service and media importer run with your host privileges. Do not enter real credentials or use production data in this preview.

## Good public demo

Show one uncut result: open an HTML file from Home, then run a Python or Rust app from Terminal in the same Aster guest. Call the demo a QEMU preview; do not claim a physical-PC or generic app compatibility test.

## Help shape Aster12

Try the Core build in QEMU and tell us what you ran, which firmware you used, and what happened. If you want to follow the next build, you can star this repository. See [CONTRIBUTING.md](CONTRIBUTING.md) for where to start.

## Files and recovery on the development branch

In Files, select a saved document with the arrow keys. **Ctrl+D** creates a numbered copy of the saved version. Unsaved editor text stays in the editor. **Ctrl+Z** restores the most recent deletion. The desktop holds up to eight deleted documents in RAM until shutdown. If a name is already in use, rename the conflicting file and retry. The undo stack is separate from the draft journal.

### Inspect a powered-off Home disk

Shut down the guest and keep the original state directory intact. Use a private directory for recovery. Run the following from the source checkout.

```sh
python3 tools/home.py history workshop-state/Home.disk
```

The two storage banks may still hold different generations. The command reports valid generations and lists added, modified and deleted filenames when both banks are readable. Changes to appearance can advance the generation too. Only retained, valid snapshots are recoverable.

If the output lists generation 1, for example, restore it into a new directory as follows. Substitute a listed generation and a new path as needed.

```sh
mkdir recovered-state
python3 tools/home.py restore workshop-state/Home.disk 1 recovered-state/Home.disk
python3 tools/home.py list recovered-state/Home.disk
python3 tools/run.py --media media/workshop-core --lite --state recovered-state
```

Restore creates a fresh v2 Home disk with saved documents and appearance, checks it and refuses to replace an existing file. Generation numbers restart. Drafts and compiled programs are separate. For journal copies, use `python3 tools/home.py recover workshop-state/Home.disk recovered-drafts` on an offline v2 image. Keep backups of both Home and Builds. Home is unencrypted.
