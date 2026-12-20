# Security posture

Aster12 Workshop is a research preview tested in disposable QEMU guests, not a host for private or production workloads. There is no persistent account sign-in, Home encryption, public-web stack, or security audit for this release. The [optional F8 session lock](SESSION-LOCK.md) lasts only until reboot. Do not store secrets in Home or attach a physical drive.

The default launcher disables networking. The optional Reader lab fixture is local and plaintext. Links in local HTML open only named Home HTML files; they neither execute scripts nor fetch internet resources. This restriction is not a promise that the renderer is safe for arbitrary untrusted files.

Use a local directory writable only by you for guest state. The launcher creates new POSIX state directories with private permissions, checks that the lock is a regular file rather than a link or special file, and refuses to overwrite a disk that appears during initialization. These are narrowly scoped host-side safeguards, not a sandbox against other users who can already modify your state directory. Power off the VM before backing up both writable disks. Keep these backups outside the active state directory.

## What can go wrong

| Risk | Protection and recovery |
|---|---|
| A program crashes or requests invalid memory permissions | The [loader](docs/EXECUTION.md) validates the complete program table, isolates user memory and denies executable anonymous buffers. A failed job returns a reason to Terminal. Stop a running job with Esc. These controls do not guarantee containment of hostile code. |
| An app disk is corrupt or signed by someone else | Workshop owner builds pin a public key in the boot pack. The kernel checks the catalog signature at boot and the selected executable digest at launch. Remove the disk with `--no-programs` or select an earlier known-good copy with `--programs`. |
| An owner key is exposed or an old version is installed | Old signed disks remain valid. Rebuild the owner image with a new trusted public key and sign reviewed apps again. Keep private keys outside the repository. Signing authenticates the catalog and does not assess app behavior. Locally compiled Builds remain unsigned. |
| A web page tries to load unrelated data | [Web mode](docs/WEB.md) accepts only fixed numbered routes. The host verifies HTTPS for the selected URLs, blocks redirects, strips markup and sends bounded text back. There are no browser cookies, guest-supplied destinations or automatic subresource requests. Treat all displayed text as untrusted. |
| A media file is corrupt | The host checks file types and limits. Reader validates dimensions, offsets, frame counts and disk bounds again. Only the desktop can call the read-only library interface. Remove the library option and restart to disconnect it. |
| A VM loses power during a write | Shut down the VM, preserve both state disks, and inspect [retained Home generations](README.md#inspect-a-powered-off-home-disk). Restore into a fresh directory. No recovery tool can recreate a generation that has already been overwritten. |

## Trust the host explicitly

Host compilers, the page parser, Pillow and FFmpeg run with the host user's permissions. Use updated tools and trusted inputs. The optional `--web-page` bridge uses a plaintext, unauthenticated loopback service. Other local users may read the selected addresses and trigger fetches. Host DNS and proxy settings determine where chosen names resolve. Use public URLs without credentials, tokens or sensitive parameters. The separate `--web-media` option fetches trusted direct files on the host before startup. Either option can expose your IP to a site.

F11 shows boot checks, network attachment and Home storage. The `tools` command reports available CPU protections. These checks cover specific settings and cannot certify the whole OS. Keep the boot image, host and VM state directory under your control.

If the maintainer enables a verified private vulnerability-reporting route, use it for sensitive findings. Share the build version, affected component and observed behavior without credentials, private disk images or other user data. Do not post sensitive reproduction material to a public issue.
