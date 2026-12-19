# Source release checklist

- Confirm that you have permission to redistribute inherited sources. Keep the existing LICENSE, copyright text and SPDX identifiers. See [dependency provenance](THIRD-PARTY.md).
- Build and test from a fresh extraction or checkout. Record the compiler, QEMU and firmware versions, tested profiles and exact media hashes. This does not make all host builds bit-for-bit reproducible.
- Publish **source only** for the initial preview. Do not attach generated binaries, vendor sources, application bundles, firmware or Home/Builds disks. The two named PNGs under site/assets are public demo captures, not guest state or test-disk exports. Before a future ISO release, review the licensing and source distribution requirements for the exact edition.
- Run `python3 tools/check_source_zip.py Aster12-v0.4.2-Workshop-Source.zip`. This is a path/type/CRC check, **not a secrets scanner** or license review. Review the source and diff separately before making them public.
- Use a pre-release with the release notes and feature matrix. Share one real repeatable demo, not a production OS claim. The two-page Reader demo is small enough for people to reproduce without signing in.

Suggested GitHub release label: **Aster12 Workshop 0.4.2 — VM Preview**.
