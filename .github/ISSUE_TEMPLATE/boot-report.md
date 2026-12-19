---
name: Boot report
about: Share an independent BIOS or UEFI result for a specific build
title: "[Boot] "
---

Please check for an existing report for the same problem first. Remove private paths,
secrets and identifiers. Keep disk images and raw logs local.

- Checkout or artifact run URL and any local changes
- Linux distribution and QEMU version
- Profile, firmware, acceleration and memory
- Expected and observed result, including the first failed step
- Optional reviewed JSON from `python3 tools/boot_report.py`
- Did the terminal examples work? Which did you try?
