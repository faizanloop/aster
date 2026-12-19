# Source release checklist

- Confirm that you have permission to redistribute inherited sources. Keep the existing LICENSE, copyright text and SPDX identifiers. See [dependency provenance](THIRD-PARTY.md).
- Build and test from a fresh extraction or checkout. Record the compiler, QEMU and firmware versions, tested profiles and exact media hashes. This does not make all host builds bit-for-bit reproducible.
- Publish **source only** for the initial preview. Do not attach generated binaries, vendor sources, application bundles, firmware or Home/Builds disks. The five approved PNGs under site/assets are two public demo captures and three host-rendered desktop previews, not guest state or test-disk exports. Before a future ISO release, review the licensing and source distribution requirements for the exact edition.
- Run `python3 tools/check_source_zip.py Aster12-v0.4.2-Workshop-Source.zip`. This is a path/type/CRC check, **not a secrets scanner** or license review. Review the source and diff separately before making them public.
- Use a pre-release with the release notes and feature matrix. Share one real repeatable demo, not a production OS claim. The two-page Reader demo is small enough for people to reproduce without signing in.

Suggested GitHub release label: **Aster12 Workshop 0.4.2 — VM Preview**.

## Candidate verification on the development branch

Pull requests run Core in the boot workflow plus Studio, Developer and Chrome checks in the profile workflow. Use the [profile workflow](https://github.com/faizanloop/aster/actions/workflows/developer-runtime.yml)
on the candidate revision via manual dispatch before tagging. A push of a
`v*` tag also triggers the full matrix. Inspect the run for the exact SHA.
For local reproduction use a separate fresh checkout per profile and run
`bash tools/check_profile.sh core`, substituting `studio` and `developer` in the
other two checkouts. The workflow file lists packages including Node 22.

| Profile | BIOS and UEFI | Additional runtime coverage |
| --- | --- | --- |
| Core | Boot, Reader, session, Files, persistence | MicroPython and SDK examples |
| Studio | Same checks | QuickJS and TinyCC examples |
| Developer | Same checks | Studio checks and CPython |

Link the successful run and record image hashes from each summary. Any skipped,
cancelled or failed profile leaves the candidate unverified. The workflow
does not publish a release or enforce repository protection rules. Review the
actual feature matrix, rollback procedure and outstanding data-loss reports
before publishing. Treat physical hardware as unsupported.
