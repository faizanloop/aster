# Local HTML and CSS on the Aster kernel

The built-in Reader has an offline document path independent of the lab NIC. In the native desktop press F1, type Reader, and press Enter. Press D for the example, or O to open the Home HTML picker. It lists only supported local `.html` filenames in name order. Choose one with the mouse or select it with Up/Down and press Enter. Home/End and Page Up/Page Down move through longer lists. You can still type an exact Home filename such as `page.html`. Esc cancels without changing the open document. Selecting a different file adds it to the local Back history. L opens the local links panel. Press 1–8 or choose a visible link, B goes back, R reloads, and Esc closes the links panel or returns to Start. History lasts only inside the local Reader session. Scrolling is keyboard-driven. This is not an Obscura, Chromium or WebKit port.

| Component | Implemented scope |
|---|---|
| Source | One plain-text Home document, maximum 8 KiB. Visible ASCII subset, bounded output buffer. |
| Markup | Headings, paragraphs, sections, line breaks, simple list bullets, preformatted lines and a few common entities. Many unknown elements have no visual effect. |
| CSS | Embedded `style` only. `body` supports `background`, `background-color`, `color`, and integer `padding` from 8 to 48 px. `h1` and `h2` set the heading color. Colors are six-digit hex. Rules are a limited subset, not full CSS cascade. |
| Local navigation | Up to eight distinct links per page. Quoted bare Home filenames ending in `.html` only. No directories, fragments, encoded paths, or network URLs. |
| Not loaded | Scripts, frames, external styles, fonts, images, forms, cookies, downloads and external links. JavaScript in the Terminal is a separate native-hosted runtime, not a Browser DOM engine. |
| Networking | Local markup never loads network content. Separate modes offer the [private HTTP lab](NETWORK-LAB.md) and [host-assisted HTTPS reading](docs/WEB.md). |

Appearance uses consistent spacing, familiar controls and matte fills. This follows Apple's emphasis on [clarity and visual hierarchy](https://developer.apple.com/design/human-interface-guidelines/design-principles/) and [alignment and grouping](https://developer.apple.com/design/human-interface-guidelines/layout), and Carbon's [spacing guidance](https://carbondesignsystem.com/designing/spacing/overview/). The Reader distinguishes content from controls rather than using gradients or simulated glass.

## Try the two-page example

After building a profile, start with a **new** sample state directory so no existing files are affected:

```sh
mkdir ./reader-demo-state
python3 tools/home.py create ./reader-demo-state/Home.disk examples/index.html examples/guide.html
python3 tools/run.py --media media/workshop-core --lite --state ./reader-demo-state
```

In Aster, open Reader, press O, choose `index.html` from the list (or type its name), then press Enter → 1 → B. The second page should open, then Back should reopen the first.

## Security notes

HTML is document data, not executable input. The parser is bundled in the existing ring-3 desktop, not in a separately isolated renderer process. The tested subset and bounded buffers are not a security audit. A production web path needs an isolated renderer, a maintained web engine and TLS stack with trustworthy certificates, storage boundaries, and a policy for active content.

Local OS sign-in is a separate milestone: enforce account and session access in the kernel, keep password verifiers in a dedicated protected store, use a maintained password-hashing implementation, rate-limit attempts, and define the disk encryption and recovery model. None of those are implied by the appearance controls.
