# Contributing

Before participating, read the [Code of Conduct](CODE_OF_CONDUCT.md).

1. Read [FEATURES.md](FEATURES.md) and choose one contained change.
2. On an x86-64 Linux build host, run `bash tools/workshop.sh core` from a clean checkout. See [README.md](README.md) for dependencies.
3. Run `bash tools/verify_workshop.sh core ./core-evidence` with QEMU and matched OVMF firmware. Use the corresponding Studio or Developer profile if testing one of the extra runtimes.
4. In your patch description, state what changed, the profile and boot mode you tested, and what remains unverified. A clean compile alone is not an application test.

Use disposable guest disks. Don't include vendor files, generated React or font bundles, virtual disks, packet captures, credentials or private test data in a patch. Report security-sensitive issues privately if the maintainer has enabled a verified private reporting route; do not attach secrets to a public issue.
