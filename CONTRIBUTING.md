# Contributing

Before participating, read the [Code of Conduct](CODE_OF_CONDUCT.md).

1. Read [FEATURES.md](FEATURES.md) and choose one contained change.
2. On an x86-64 Linux build host, run `bash tools/workshop.sh core` from a clean checkout. See [README.md](README.md) for dependencies.
3. Run `bash tools/verify_workshop.sh core ./core-evidence` with QEMU and matched OVMF firmware. Use the corresponding Studio or Developer profile if testing one of the extra runtimes.
4. In your patch description, state what changed, the profile and boot mode you tested, and what remains unverified. A clean compile alone is not an application test.

Use disposable guest disks. Don't include vendor files, generated React or font bundles, virtual disks, packet captures, credentials or private test data in a patch. Report security-sensitive issues privately if the maintainer has enabled a verified private reporting route; do not attach secrets to a public issue.

## First contribution without a VM

On x86-64 Linux, use a C compiler and Python 3.12+ to run
`python3 -m unittest discover -s tests -p 'test_*.py'`.
For a small first patch, add a boundary case to `tests/test_workshop.py` and
explain the expected result from `sdk/workshop.c`. For documentation, check
the first experiment on a fresh machine and clarify the first confusing step.

## Test a boot independently

After building Core, run:

```sh
python3 tools/boot_report.py --profile core --ovmf /usr/share/OVMF
```

This runs both disposable checks with TCG and prints local JSON. The checkout
revision identifies your working tree's HEAD. Image hashes identify the actual
media, which may be older or built with local changes. Elapsed time includes
launcher startup and shutdown. It is not a kernel benchmark.

For a failed check, reproduce with `python3 tools/run.py --check --lite --media media/workshop-core`
and add `--uefi --ovmf /usr/share/OVMF` for UEFI. Review any output before sharing.
Search [existing reports](https://github.com/faizanloop/aster/issues?q=is%3Aissue+boot)
or use the [boot report template](https://github.com/faizanloop/aster/issues/new?template=boot-report.md).
Please combine results from a single machine into one report.

## Visual changes

With ImageMagick, DejaVu, Pillow, Make, GCC and binutils, run
`bash tools/preview_desktop.sh`. Compare the three 1280 × 720 images in
`build/scene-*.png`. The tool uses a fixed date and simulated Home status.
Check the real guest separately, including F7, high contrast and a reboot.
