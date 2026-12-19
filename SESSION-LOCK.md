# Native session lock

Press **F8** in the Aster desktop. The first time in each boot, enter and confirm a temporary passphrase (12–64 printable characters). Aster locks immediately after enrollment. Press Enter with the matching passphrase to unlock. F8 locks again without re-enrolling until that VM reboots. Escape cancels setup, not an already locked session.

- The desktop hides all windows and captures the keyboard in a masked field.
- The kernel keeps the salted verifier in memory, gates the locked desktop's syscalls and prevents other user tasks from running during the lock. Enrollment and locking wait until active hosted jobs finish.
- The verifier uses the existing Monocypher Argon2id and constant-time comparison routines. Enrollment needs a secure random source and enough guest RAM to reserve a 19 MiB working area. Temporary buffers and the working area are cleared after use. Failed attempts are rate limited in the kernel.
- Reboot clears the lock. This is **not** a login account, boot password, secure resume mechanism, disk encryption, or protection from an administrator or the host controlling the VM. Do not use a real or reused password in this preview.

To run the disposable QEMU checks after building Developer:

```sh
python3 tests/session_guest.py --media media/workshop-developer \
  --ovmf /usr/share/OVMF --output ./session-evidence
```
