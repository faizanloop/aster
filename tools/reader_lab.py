# SPDX-License-Identifier: GPL-2.0-only
"""Isolated, fixed-content HTTP service for Aster Reader. No file serving."""
from contextlib import contextmanager
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from threading import Thread

PAGES = {
    "/markup": b"<style>h1{color:#19493d}</style><h1>Lab HTML</h1><p>Native rendering over a private HTTP link.</p>",
    "/": b"# Welcome to Aster Reader\nThis document was fetched over the VM lab network.\n\nOpen Status to see the connection scope.\n",
    "/status": b"# Aster lab status\nPrivate HTTP only. No public internet or host files.\n\nThis read-only link is enabled only for this VM session.\n",
}

def qemu_flags(port):
    if not 0 < port < 65536:
        raise ValueError("invalid lab port")
    return [
        "-chardev", f"socket,id=readerhttp,host=127.0.0.1,port={port},reconnect-ms=100",
        "-netdev", "user,id=lab,restrict=on,ipv6=off,guestfwd=tcp:10.0.2.100:80-chardev:readerhttp",
        "-device", "virtio-net-pci,disable-modern=on,mac=52:54:00:41:53:54,netdev=lab",
    ]

class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        page = PAGES.get(self.path)
        if page is None:
            self.send_error(404)
            return
        self.send_response(200)
        mime = "text/html" if self.path == "/markup" else "text/plain"
        self.send_header("Content-Type", mime+"; charset=us-ascii")
        self.send_header("Content-Length", str(len(page)))
        self.end_headers()
        self.wfile.write(page)
    def log_message(self, *_):
        pass

@contextmanager
def fixture():
    with ThreadingHTTPServer(("127.0.0.1", 0), Handler) as server:
        t=Thread(target=server.serve_forever, daemon=True)
        t.start()
        try:
            yield qemu_flags(server.server_port)
        finally:
            server.shutdown()
            t.join(3)
