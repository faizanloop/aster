# Security posture

Aster12 Workshop is a research preview tested in disposable QEMU guests, not a host for private or production workloads. There is no persistent account sign-in, Home encryption, public-web stack, or security audit for this release. The [optional F8 session lock](SESSION-LOCK.md) lasts only until reboot. Do not store secrets in Home or attach a physical drive.

The default launcher disables networking. The optional Reader lab fixture is local and plaintext. Links in local HTML open only named Home HTML files; they neither execute scripts nor fetch internet resources. This restriction is not a promise that the renderer is safe for arbitrary untrusted files.

Use a local directory writable only by you for guest state. The launcher creates new POSIX state directories with private permissions, checks that the lock is a regular file rather than a link or special file, and refuses to overwrite a disk that appears during initialization. These are narrowly scoped host-side safeguards, not a sandbox against other users who can already modify your state directory. Power off the VM before backing up both writable disks. Keep these backups outside the active state directory.

If the maintainer enables a verified private vulnerability-reporting route, use it for sensitive findings. Share the build version, affected component and observed behavior without credentials, private disk images or other user data. Do not post sensitive reproduction material to a public issue.
