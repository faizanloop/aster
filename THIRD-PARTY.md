# Dependency provenance

This source ZIP includes Aster code, build instructions and dependency manifests. It does not include built dependencies. Preserve the inherited copyright notices and GPL-2.0-only source markings. Do not use the project's LICENSE as a substitute for dependency notices.

| Build area | Where to check origin and terms |
|---|---|
| Core | Pinned MicroPython and Monocypher inputs in `tools/fetch_vm_beta_sources.py`; review their archive LICENSE/LICENCE files. The atlas generator reads installed DejaVu fonts; check their installed copyright notice before distributing generated assets. |
| Studio | QuickJS and TinyCC source pins in `tools/fetch_vm_beta_sources.py` and relevant port scripts. Review upstream LICENSE/COPYING, including runtime/static-link considerations. React, Sucrase and other npm inputs are locked in `ports/react/package-lock.json`; retain applicable notices for any shipped JS bundle. |
| Developer | CPython, musl, SQLite, zlib, bzip2, xz and OpenSSL inputs and checksums in `ports/PYTHON-SHA256SUMS`. Review the exact upstream license and notice files as a release gate before sharing media containing these binaries. |
| Optional host features | The signing tool uses OpenSSL 3. Media import uses Pillow and the host's FFmpeg installation. No codecs or example videos are bundled. The web guide links to an external MDN CC0 sample. |
| Local testing tools | QEMU, OVMF and host compilers are separate tools. They are not part of the source ZIP. |

A source-only release and a downloadable ISO are different artifacts. Review the final ISO's dependency and license obligations separately before publishing it.
