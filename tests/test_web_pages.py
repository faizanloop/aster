# SPDX-License-Identifier: GPL-2.0-only
"""Reader bridge tests. All upstream HTTPS exchanges are simulated."""
from email.message import Message
from http.client import HTTPConnection
from io import BytesIO
import json
from pathlib import Path
import re
import ssl
import subprocess
import sys
import unittest
from unittest.mock import patch
from urllib.error import URLError

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from tools import reader_lab, web_pages

PAGES = ("https://example.com/", "https://example.com/guide")


class Response(BytesIO):
    def __init__(self, data=b"Body", mime="text/html", status=200):
        super().__init__(data)
        self.status = status
        self.headers = Message()
        self.headers["Content-Length"] = str(len(data))
        if mime:
            self.headers["Content-Type"] = mime


class HTTPSPages(unittest.TestCase):
    def render(self, response):
        with patch.object(web_pages.HTTPSHandler, "https_open", autospec=True, return_value=response) as send:
            text = web_pages.page_text(PAGES[0], PAGES)
            send.assert_called_once()
            handler, request = send.call_args.args
            self.assertEqual(request.get_method(), "GET")
            self.assertEqual(request.full_url, PAGES[0])
            self.assertEqual(request.get_header("Accept-encoding"), "identity")
            self.assertIsNone(request.get_header("Cookie"))
            self.assertIsNone(request.get_header("Authorization"))
            self.assertTrue(handler._context.check_hostname)
            self.assertEqual(handler._context.verify_mode, ssl.CERT_REQUIRED)
            return text

    def test_inert_html_and_approved_link_numbers(self):
        html = b"""<head><title>Metadata</title><style>CSS</style></head>
            <h1>A &amp; B</h1><script>hidden</script><img src="/photo">
            <p><a href="/guide#news">Guide</a> <a href="https://other.example/">Other</a></p>
            <iframe src="/frame">hidden</iframe><ul><li>First<li>Second</ul>"""
        self.assertEqual(self.render(Response(html)), "# A & B\n[2] Guide Other\n- First\n- Second")

    def test_metadata_title_when_no_heading(self):
        html = b"<head><title>A simple page</title></head><p>Text</p>"
        self.assertEqual(self.render(Response(html)), "# A simple page\nText")

    def test_plain_text_not_interpreted_as_html(self):
        data = "Café\tI\r\n<b>text</b>\x00\x1b".encode()
        self.assertEqual(self.render(Response(data, "text/plain; charset=UTF-8")), "Cafe I\n<b>text</b>")

    def test_reject_redirect_without_visiting_target(self):
        redirect = Response(status=302)
        redirect.headers["Location"] = PAGES[1]
        self.assertIn("Redirect blocked", self.render(redirect))

    def test_invalid_responses(self):
        compressed = Response()
        compressed.headers["Content-Encoding"] = "gzip"
        ambiguous = Response()
        ambiguous.headers["Content-Type"] = "text/plain"
        short = Response()
        short.headers.replace_header("Content-Length", "42")
        conflict = Response()
        conflict.headers["Transfer-Encoding"] = "chunked"
        cases = [(Response(status=401), "HTTP 401"), (Response(mime=None), "Only HTML"),
                 (Response(mime="video/webm"), "Only HTML"), (ambiguous, "Only HTML"),
                 (Response(mime="text/html; charset=utf-7"), "Unsupported text encoding"),
                 (compressed, "compressed"), (short, "incomplete"), (conflict, "response format"),
                 (Response(b"a" * (web_pages.SOURCE_LIMIT + 1)), "512 KiB"),
                 (Response(b"<script>program()</script>"), "No readable text")]
        for response, reason in cases:
            with self.subTest(reason=reason):
                text = self.render(response)
                self.assertTrue(text.startswith("# Could not load page\n"))
                self.assertIn(reason, text)

    def test_certificate_error_stops_fetch_without_retry(self):
        error = URLError(ssl.SSLCertVerificationError("private diagnostic"))
        with patch.object(web_pages.HTTPSHandler, "https_open", side_effect=error) as send:
            text = web_pages.page_text(PAGES[0], PAGES)
        send.assert_called_once()
        self.assertIn("could not verify", text)
        self.assertNotIn("private diagnostic", text)


class PageCatalog(unittest.TestCase):
    def test_invalid_choices(self):
        for url in ["file:///foo", "http://example.com", "https://example.com:443/",
                    "https://user:pass@example.com/", "https://localhost/", "https://foo.localhost/",
                    "https://192.168.0.1/", "https://[::1]/", "https://0x7f.0x1/",
                    "https://127.1/", "https://a..b", "https://example.com/\r\nx", "https://a.b/foo bar",
                    "https://a.b/\\q", "https://a.b/#z", "https://a.b/%zz", PAGES[0] + "a" * 201]:
            with self.subTest(url=url), self.assertRaises(ValueError):
                web_pages.WebPages([url])
        for urls in [(), (PAGES[0], PAGES[0]), [PAGES[0] + str(n) for n in range(9)]]:
            with self.assertRaises(ValueError):
                web_pages.WebPages(urls)

    def test_only_exact_routes_can_request_an_approved_page(self):
        pages = web_pages.WebPages(PAGES)
        with patch.object(web_pages.subprocess, "run") as worker:
            for path in ("/", "/web/", "/web/0", "/web/3", "/web/1?x=1", "/web/01", "/web/1/../2", PAGES[0]):
                self.assertIsNone(pages.lookup(path))
            self.assertEqual(pages.lookup("/web"), b"aster://web\n# Web pages\n1. https://example.com/\n2. https://example.com/guide")
            worker.assert_not_called()
            worker.return_value.stdout = b"X" * web_pages.BODY_LIMIT
            body = pages.lookup("/web/2")
            self.assertEqual(len(body), web_pages.BODY_LIMIT)
            self.assertTrue(body.startswith(PAGES[1].encode() + b"\n"))
            self.assertTrue(body.endswith(b"[Page shortened]"))
            self.assertEqual(json.loads(worker.call_args.kwargs["input"]), [list(PAGES), 1])
            self.assertEqual(worker.call_args.kwargs["timeout"], web_pages.DEADLINE)
            self.assertNotIn(PAGES[1], worker.call_args.args[0])

    def test_busy_and_timeout_recovery(self):
        pages = web_pages.WebPages(PAGES)
        with patch.object(web_pages.subprocess, "run") as worker:
            with pages.busy:
                self.assertIn(b"in progress", pages.lookup("/web/1"))
                worker.assert_not_called()
            worker.side_effect = subprocess.TimeoutExpired("worker", 8)
            self.assertIn(b"timed out", pages.lookup("/web/1"))
            worker.side_effect = None
            worker.return_value.stdout = b"# Hello"
            self.assertEqual(pages.lookup("/web/1"), b"https://example.com/\n# Hello")

    @patch.object(reader_lab, "reconnect_settings", return_value=("reconnect=1", 1.2))
    def test_loopback_services_are_separate(self, _):
        def get(flags, path, status, mime="text/plain"):
            port = int(re.search(r"port=(\d+)", flags[1]).group(1))
            conn = HTTPConnection("127.0.0.1", port, timeout=2)
            try:
                conn.request("GET", path)
                response = conn.getresponse()
                data = response.read()
                self.assertEqual(response.status, status)
                self.assertEqual(int(response.headers["Content-Length"]), len(data))
                if status == 200:
                    self.assertEqual(response.headers.get_content_type(), mime)
                return data
            finally:
                conn.close()

        with reader_lab.fixture("qemu", PAGES) as flags, patch.object(web_pages.subprocess, "run") as worker:
            self.assertIn("restrict=on", flags[3])
            get(flags, "/markup", 404)
            get(flags, "//web/1", 404)
            get(flags, "/web/3", 404)
            self.assertIn(b"# Web pages", get(flags, "/web", 200))
            worker.assert_not_called()
            worker.return_value.stdout = b"# Hello"
            self.assertEqual(get(flags, "/web/1", 200), b"https://example.com/\n# Hello")
        with reader_lab.fixture("qemu") as flags:
            get(flags, "/web", 404)
            self.assertEqual(get(flags, "/markup", 200, "text/html"), reader_lab.PAGES["/markup"])


if __name__ == "__main__":
    unittest.main()
