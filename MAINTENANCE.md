# Aster12 maintenance and verification

Maintainer: Faizan Ahmed · [Source](https://github.com/faizanloop/aster) · [Issues](https://github.com/faizanloop/aster/issues) · [Reviews](https://github.com/faizanloop/aster/pulls)

Aster gives systems learners a small experiment they can trace from a C function to a running desktop guest. The current scope is a disposable QEMU lab. Start with the [first experiment](README.md#first-experiment). Code assistance is credited in the README.

## How to verify maintenance

- Compare [change history](CHANGELOG.md) with [commits](https://github.com/faizanloop/aster/commits/main/). Unreleased commits are separate from [published releases](https://github.com/faizanloop/aster/releases).
- Review the [Core workflow](.github/workflows/boot-images.yml), [profile checks](.github/workflows/developer-runtime.yml) and [run history](https://github.com/faizanloop/aster/actions). A workflow definition describes intent. Only a completed run establishes its result for a revision.
- Read [the release record](TESTED.txt), [security boundaries](SECURITY.md) and [release checklist](RELEASING.md). Use [independent reports](https://github.com/faizanloop/aster/issues?q=is%3Aissue+%22%5BBoot%5D%22) to find environments beyond the maintainer's setup.

## Review cycle

1. Reproduce a report with disposable data and record the first divergent step. Give data loss and boot regressions priority.
2. Add a failing test, review the fix against the relevant ABI or storage format and link the report to the patch. Close only after verifying the fix.
3. For each candidate, review third-party provenance, run the three-profile matrix and compare the results with the prior release. Include regressions and untested paths in the release notes.
4. Use Codex to draft regression tests, summarize CI failures and compare documentation with code. The maintainer reviews changes and release evidence before publication.

## Evidence of use

For a project update, record a date and source URL for each number. Count distinct external contributors with merged work and distinct independent testers with reproducible reports. Deduplicate machines, reruns and mirrors. Count resolved defects with linked fixes separately from questions and duplicates. Cite third-party technical writeups individually. Leave unknown counts unreported.

## Before expanding support

Rehearse interrupted writes, recovery, upgrade and rollback on disposable copies. Measure repeated cold starts and extended sessions on a specified reference VM. Document application isolation and obtain independent review before handling private workloads. Keep physical installation outside the support scope until separately tested.
