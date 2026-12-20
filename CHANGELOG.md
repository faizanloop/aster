# Unreleased

- Reader can display selected HTTPS pages through an opt-in host service. F1 finds **Web pages** and **Media library**. Images and short silent clips can come from a read-only local library or trusted direct HTTPS files imported before boot.
- Workshop owner builds can run signed SDK apps from a separate disk. Inspect apps and requested permissions before signing. Install, update and uninstall operations write new disks for rollback.
- Native program loading validates all ELF segments before mapping. Hosted memory permissions preserve the distinction between code and data. Program stops report the cause even when the output buffer is full.

- Files can duplicate saved documents with Ctrl+D and undo the last eight deletions during a session. The offline Home tool lists available generations and restores one to a separate verified image.

- Added launcher filters, result position, paging and Ctrl+K. Added a fourth host preview and a profile, firmware and mode selector for the QEMU quickstart.

- Added a local BIOS and UEFI report tool, a contributor template and website guides.

- Desktop backgrounds now render three layered landscapes. The dock distinguishes active and open windows by shape, and the clock has more space.
- Release verification covers Core, Studio and Developer on BIOS and UEFI. See RELEASING.md for the required evidence.

- In Files, press **/** to jump to a filename prefix, regardless of capitalization. A match highlights the document without opening or changing it.
- Floating Appearance fits its controls in a shorter panel. System Status keeps its taller layout, and changing tabs preserves snapped or maximized windows.

# Aster12 Workshop 0.4.2

- Native passphrase lock for the current boot, with kernel scheduling and syscall gating, masked input, and throttled retries. No password is written to Home.
- Static project website under `site/`, with a manual GitHub Pages workflow, configured canonical/preview links, sitemap and a machine-readable scope summary.
- Added community rules and a BSD-3-Clause license for the newly authored site source. The inherited OS remains GPL-2.0-only.
- Added an inert HTML rendering fixture over the existing private HTTP lab. Public browsing and secure network sign-in remain out of scope until the public-web milestones are implemented and passed.

## Aster12 Workshop 0.4.1

- Local Reader links now navigate between Home HTML files without using the network. Added a bounded Back history, Reload, a missing-target message that preserves the current page, and a two-page source example.
- Added a feature matrix, contribution and release checklists, dependency provenance notes, and an archive preflight.
- The source release does not add a full browser, password accounts, in-guest Rust compilation or physical PC support.

## Aster12 Workshop 0.4.0

- Aster's own x86-64 kernel boots the Core, Studio and optional Developer profiles. No Linux guest, WSL integration, firmware or compiled payload is shipped in this source archive.
- Reader opens offline Home HTML files with a documented, inert subset of embedded CSS. The separately selected lab reader remains restricted to private plaintext HTTP.
- Three matte wallpaper colors, smaller appearance controls, light/dark themes, keyboard selection and a reset that does not edit documents.
- Four useful compiled commands in the Workshop suite: descriptive statistics, integer base conversions, text counts and greatest common divisor.
- One Python launcher for Linux and Windows invocation. Initialize Home and Builds by staging and replacing complete files under a per-state lock. Preflight both disks before copying. Lock ownership is tied to the launcher process.
- Build convenience commands produce separate media directories. The UEFI payload is always relinked with the selected profile's application pack, even when the kernel did not change.
- Next milestones: in-guest Rust toolchain, process-isolated standards-based web rendering, general secure networking and kernel-enforced password accounts.

Base: Aster12 v0.3.3 Reader Lab source, SHA-256 `2d9c51ca1865cf5ba5f8c54babbd06dd14abecd514992f10e5f4c59013ab0398`.
