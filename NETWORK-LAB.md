# Native Reader lab in Aster12 Workshop

Normal VM boots are offline. The optional Reader lab is a private HTTP document fixture, not a public network or general-purpose browser.

To display text from selected HTTPS addresses, use [web mode](docs/WEB.md) instead. The two options are mutually exclusive and neither allows arbitrary guest networking.

## Run the fixture

```sh
bash tools/workshop.sh developer
python3 tools/run.py --media media/workshop-developer --state ./reader-lab-state --lite --ram 256 --reader-lab
```

Add `--uefi` and a matched Open Virtual Machine Firmware directory if needed. Open Reader with F1. **1** loads the plain-text document, **2** loads plaintext status, and **3** loads the dedicated small HTML/CSS fixture. **R** reloads, **H** returns to Start, and arrows scroll. **F6** opens the guest resource monitor.

## What actually crosses the wire

- QEMU uses an explicitly enabled restricted virtual NIC and one host-loopback forwarding path. The fixture serves three fixed responses from memory, not files or public URLs.
- The Aster kernel handles VirtIO and restricts traffic to the lab service. The native desktop handles the bounded ARP/TCP/HTTP path and renders the HTML itself. The host fixture supplies bytes, not screenshots or remote rendering.
- Only the fixed markup route accepts HTML. The text routes require plaintext. The Reader requires a successful identity-encoded response with explicit length and bounded headers. The markup uses the same limited inert HTML/CSS renderer and cannot open network links, scripts, forms, downloads or external resources.
- No public Internet access, DNS, arbitrary URL bar, HTTPS, cookies, storage or account sign-in. Normal JavaScript and CPython runtimes are separate from Reader.

Run `python3 tests/reader_lab.py --media media/workshop-developer --output ./reader-proof --negative` to verify the data path, unexpected MIME rejection and network-off behavior. Add `--ovmf /usr/share/OVMF` to test UEFI, or `--micropython` for Core. See [TESTED.txt](TESTED.txt) for recorded results.
