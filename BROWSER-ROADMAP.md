# Public web browser: not yet implemented

Today the native Reader opens local HTML documents and can render a small HTML document received from a fixed private HTTP fixture. It does not reach arbitrary sites. No Linux guest or host browser has been added as a substitute.

A public-web release needs separate gates:

1. **Networking:** general guest sockets, a maintained transport stack, DNS, time, and clear disconnected/error states. Keep the isolated fixture and default-off mode for QA.
2. **Verified HTTPS:** port a maintained TLS client as a normal userspace dependency, use a maintained trust store, and fail closed on expired, untrusted or mismatched certificates. Do not ask users to bypass certificate errors.
3. **Separate rendering process:** remove parsing of untrusted network documents from the desktop process. Run with no Home or account data access and resource limits.
4. **Useful web subset:** navigate real pages with explicit origin and capability boundaries. Expand toward standards only after the isolated renderer and safety checks pass. Do not present a local HTML demo as a browser.

Before claiming public browsing, show an actual public HTTPS website loaded by an Aster userspace client, the visible URL and offline behavior, and proof of certificate enforcement. A full modern browser is a separate milestone.
