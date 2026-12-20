# Read selected HTTPS pages and open direct media

The native Reader can display text from up to eight public HTTPS pages selected at launch. Python on the host retrieves each page on demand and verifies its certificate. Aster renders the resulting text in the guest. Normal boots stay offline.

## Open a page

After [building Core](../README.md#build-and-boot), run this from the repository root with an internet-connected host and current CA certificates.

```sh
python3 tools/run.py --media media/workshop-core --lite --live \
  --web-page 'https://example.com/' \
  --web-page 'https://www.iana.org/help/example-domains'
```

1. Press **F1**, type **Reader** and press **Enter**.
2. Press **W** to see your numbered pages. Opening the list makes no upstream request.
3. Press **1** for the first page. Check the address in Reader. Links to other selected pages carry a number such as **[2]**. Press that number to open the page.
4. Use the arrows, **Page Up**, **Page Down**, **Home** and **End** to scroll. **B** goes back, **R** reloads, **W** returns to the page list and **H** opens Start.

Repeat `--web-page` for each distinct address. To change the list, close the VM and launch it again. Choose the final public URL, including its path. Each address must start with `https://`, use a DNS name and fit in 200 visible ASCII characters. Omit port numbers, credentials and fragments. Redirects stop at an error page.

## Open a photo or play a short video

Use `--web-media` once for each **trusted direct file URL**. This example imports a screenshot from the project and a short CC0 video from MDN. It requires current host versions of Pillow and FFmpeg with the `fd` input protocol.

```sh
python3 tools/run.py --media media/workshop-core --lite --live \
  --web-media 'https://raw.githubusercontent.com/faizanloop/aster/main/site/assets/reader.png' \
  --web-media 'https://interactive-examples.mdn.mozilla.net/media/cc0-videos/flower.mp4'
```

Press **F1**, open **Reader** and press **M**. Select **Web-1.png** or **Web-2.mp4** with the arrows and press **Enter**. **Space** toggles playback, **Left/Right** seek one second and **Esc** returns to the library. Video plays without sound.

- The host downloads and converts the files before boot. The resulting read-only library works offline. Original downloads are removed after conversion. The launcher removes the temporary disk on normal exit.
- Choose up to eight distinct HTTPS file addresses using the same URL rules as pages. Accepted types are PNG, JPEG, BMP, WebP, GIF, MP4 and WebM. Each file needs a matching HTTP content type and format. Playlists, embedded players, redirects, streaming and site login are unsupported.
- The importer allows 32 MiB per download, 64 MiB combined and 20 seconds per request. Conversion has a 150-second overall deadline. The [media library limits](MEDIA.md) on dimensions, frame count and disk size also apply. If an item fails, launch stops before the VM boots.
- You can combine `--web-media` with `--web-page` for a separate text reading list. `--web-media` alone leaves guest networking off. Use either `--web-media` or `--library` in one launch.
- Only supply files from sources you trust. The importer runs host codecs with your privileges. Certificate and format checks cannot guarantee that a file is safe to decode. Keep the host tools updated.

## What to expect from web pages

Reader shows headings, paragraphs, list items and plain text. It reduces text to the desktop's ASCII character set, so some languages and symbols will be lost. Scripts never run. The service skips embedded files, remote styles, images, video, cookies, login and form submission. Sites that depend on JavaScript may have little readable content. Use the separate [media library](MEDIA.md) for local photos and clips.

The host accepts identity-encoded HTML or plain text up to 512 KiB per page. It limits each request to eight seconds and handles one fetch at a time. The address and displayed text share a 12 KiB limit. Shortened pages end with `[Page shortened]`. On an error, check the selected address, host connectivity, clock, trust store and proxy configuration. Leave certificate verification enabled.

## Where the network boundary sits

- The `--web-page` option enables a restricted QEMU network and a host loopback service for this session. The [private lab](../NETWORK-LAB.md) is a separate option. Only one of these modes can be active.
- The guest asks for a list or a page number over a **plaintext** VM link. The host uses the addresses supplied at launch. It never forwards guest headers or takes a destination from page content. A fresh Python worker performs the HTTPS request and extracts text. The guest has no general DNS, sockets or TLS client.
- Use trusted public sites and a trusted host. The launcher rejects literal IPs and common local hostnames. Host DNS and configured proxies still determine where a name resolves. A chosen site can see requests from the host. Local processes can reach the loopback service, read the list and trigger requests while it is running. URLs may also appear in process listings and shell history. Keep private links, tokens, personal data and internal services out of this feature.
- Page content can imitate link labels or instructions. Verify the destination using the numbered list before following a link. Only the selected addresses can be requested. The worker runs with the host user's privileges. Parsing untrusted HTML still carries risk.

Run `python3 tests/test_web_pages.py` and `python3 tests/test_web_media.py` for offline checks of TLS enforcement, response limits, text extraction, media conversion, allowed routes and lab separation. The tests simulate upstream responses and make real requests only to loopback.
