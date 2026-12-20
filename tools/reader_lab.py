# SPDX-License-Identifier: GPL-2.0-only
"""Loopback service for the Reader lab or selected web pages."""
from contextlib import contextmanager
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from threading import BoundedSemaphore, Thread
import re
import subprocess

if __package__:
    from .web_pages import WebPages
else:  # tools/run.py
    from web_pages import WebPages

PAGES = {
    "/markup": b"<style>h1{color:#19493d}</style><h1>Lab HTML</h1><p>Native rendering over a private HTTP link.</p>",
    "/": b"# Welcome to Aster Reader\nThis document was fetched over the VM lab network.\n\nOpen Status to see the connection scope.\n",
    "/status": b"# Aster lab status\nPrivate HTTP only. No public internet or host files.\n\nThis read-only link is enabled only for this VM session.\n",
}

def reconnect_settings(qemu):
    """QEMU 9.2 introduced millisecond socket reconnect delays."""
    version = subprocess.check_output([qemu, "--version"], text=True, timeout=10)
    match = re.search(r"QEMU emulator version (\d+)\.(\d+)", version)
    if not match:
        raise ValueError("Could not determine QEMU version for the Reader lab")
    if tuple(map(int, match.groups())) >= (9, 2):
        return "reconnect-ms=100", 0.2
    return "reconnect=1", 1.2


def qemu_flags(port, reconnect):
    if not 0 < port < 65536:
        raise ValueError("invalid lab port")
    return [
        "-chardev", f"socket,id=readerhttp,host=127.0.0.1,port={port},{reconnect}",
        "-netdev", "user,id=lab,restrict=on,ipv6=off,guestfwd=tcp:10.0.2.100:80-chardev:readerhttp",
        "-device", "virtio-net-pci,disable-modern=on,mac=52:54:00:41:53:54,netdev=lab",
    ]

class ReaderServer(ThreadingHTTPServer):
    """Allow the QEMU socket to reconnect while a previous request finishes."""

    def __init__(self, web_pages):
        self.web = WebPages(web_pages) if web_pages else None
        self.slots = BoundedSemaphore(4)
        super().__init__(("127.0.0.1", 0), Handler)

    def process_request(self, request, address):
        if not self.slots.acquire(blocking=False):
            self.shutdown_request(request)
            return
        try:
            super().process_request(request, address)
        except Exception:
            self.slots.release()
            raise

    def process_request_thread(self, request, address):
        try:
            super().process_request_thread(request, address)
        finally:
            self.slots.release()


class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        web = self.server.web
        if self.path != self.requestline.split()[1]:  # Reject normalized // paths.
            self.send_error(404)
            return
        page = web.lookup(self.path) if web else PAGES.get(self.path)
        if page is None:
            self.send_error(404)
            return
        self.send_response(200)
        mime = "text/html" if self.path == "/markup" else "text/plain"
        self.send_header("Content-Type", mime+"; charset=us-ascii")
        self.send_header("Content-Length", str(len(page)))
        self.end_headers()
        try:
            self.wfile.write(page)
        except ConnectionError:
            pass  # Reader closed the page before the response arrived.

    def log_message(self, *_):
        pass

@contextmanager
def fixture(qemu, web_pages=()):
    reconnect, _ = reconnect_settings(qemu)
    with ReaderServer(web_pages) as server:
        t=Thread(target=server.serve_forever, daemon=True)
        t.start()
        try:
            yield qemu_flags(server.server_port, reconnect)
        finally:
            server.shutdown()
            t.join(3)
