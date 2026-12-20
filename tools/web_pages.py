# SPDX-License-Identifier: GPL-2.0-only
"""Project explicitly selected HTTPS pages to bounded, inert Reader text."""
from html.parser import HTMLParser
from http.client import HTTPException
import json
from pathlib import Path
import re
import ssl
import subprocess
import sys
from threading import Lock
import unicodedata
from urllib.error import URLError
from urllib.parse import urldefrag, urljoin, urlsplit
from urllib.request import HTTPSHandler, OpenerDirector, ProxyHandler, Request

SOURCE_LIMIT = 512 * 1024
BODY_LIMIT = 12 * 1024
DEADLINE = 8
LABEL = re.compile(r"[a-zA-Z0-9](?:[a-zA-Z0-9-]{0,61}[a-zA-Z0-9])?")
ADDRESS = re.compile(r"https://[a-zA-Z0-9.-]+(?:[/?][a-zA-Z0-9_./~!$&'()*+,;=:@%?-]*)?")


def validate(url):
    # Only operator-supplied DNS names on the standard HTTPS port. No literal
    # IPs, alternate numeric address forms, credentials, fragments or controls.
    if (not isinstance(url, str) or len(url) > 200 or not ADDRESS.fullmatch(url)
            or re.search(r"%(?![0-9a-fA-F]{2})", url)):
        raise ValueError("Use an HTTPS URL of up to 200 ASCII characters, without credentials or fragments")
    labels = urlsplit(url).hostname.split(".")
    if (len(labels) < 2 or any(not LABEL.fullmatch(label) for label in labels)
            or not labels[-1].isalpha() or labels[-1] in {"localhost", "local", "internal"}):
        raise ValueError("Use a public DNS name for each URL")


class ReaderText(HTMLParser):
    """Extract visible text, keeping only links the operator has also selected."""

    hidden = {"head", "script", "style", "template", "iframe", "svg", "object"}
    headings = {"h1", "h2", "h3", "h4", "h5", "h6"}
    blocks = {"p", "div", "li", "br", "hr", "tr", "section", "article", "pre", "blockquote"} | headings

    def __init__(self, url, urls):
        super().__init__()
        self.url = url
        self.urls = urls
        self.skip = None
        self.title_open = False
        self.title = []
        self.parts = []

    def handle_starttag(self, tag, attrs):
        if tag == "title" and self.skip in {None, "head"}:
            self.title_open = True
            return
        if self.skip == "head" and tag == "body":
            self.skip = None  # </head> may be omitted.
            self.title_open = False
        if self.skip:
            return
        if tag in self.hidden:
            self.skip = tag
        elif tag in self.blocks:
            self.parts.append("\n")
            if tag in self.headings:
                self.parts.append("# ")
            elif tag == "li":
                self.parts.append("- ")
        elif tag in {"td", "th"}:
            self.parts.append(" ")
        elif tag == "a":
            href = dict(attrs).get("href")
            if href and not href.startswith("#"):
                try:
                    dest = urldefrag(urljoin(self.url, href)).url
                except ValueError:
                    return
                if dest in self.urls:
                    self.parts.append(f" [{self.urls.index(dest) + 1}] ")

    def handle_endtag(self, tag):
        if tag in {"title", "head"}:
            self.title_open = False
        if tag == self.skip:
            self.skip = None
        elif not self.skip and tag in self.blocks:
            self.parts.append("\n")

    def handle_data(self, data):
        if self.title_open:
            self.title.append(data)
        elif not self.skip:
            self.parts.append(re.sub(r"\s+", " ", data))

    def render(self, html):
        self.feed(html)
        self.close()
        lines = "".join(self.parts).splitlines()
        lines = [" ".join(line.split()) for line in lines if line.strip()]
        if lines and self.title and not any(line.startswith("# ") for line in lines):
            lines.insert(0, "# " + " ".join("".join(self.title).split()))
        return "\n".join(lines)


def plain_text(text):
    text = text.replace("\r\n", "\n").replace("\r", "\n")
    text = text.translate(str.maketrans({"\t": " ", "’": "'", "“": '"', "”": '"', "–": "-", "—": "-"}))
    text = unicodedata.normalize("NFKD", text)
    return re.sub(r"[^ -~\n]", "", text).strip()


class PageError(Exception):
    """A fixed, safe diagnostic to display in the guest."""


def download(url, types, limit, unsupported, too_large):
    """Retrieve one exact, approved URL with no subrequests or redirects."""
    validate(url)
    # No redirect, cookie, file, FTP or authentication handlers. Only the
    # configured proxy and the host's verified HTTPS transport participate.
    opener = OpenerDirector()
    opener.add_handler(ProxyHandler())
    opener.add_handler(HTTPSHandler(context=ssl.create_default_context()))
    request = Request(url, headers={"Accept": ", ".join(types), "Accept-Encoding": "identity",
                                    "User-Agent": "Aster12-Reader"})
    with opener.open(request, timeout=5) as response:
        if 300 <= response.status < 400:
            raise PageError("Redirect blocked. Supply the final HTTPS address at launch.")
        if response.status != 200:
            raise PageError(f"Site returned HTTP {response.status}.")
        headers = response.headers
        mime = headers.get("Content-Type", "").split(";", 1)[0].strip().lower()
        if len(headers.get_all("Content-Type", [])) != 1 or mime not in types:
            raise PageError(unsupported)
        if any(v.lower() != "identity" for v in headers.get_all("Content-Encoding", [])):
            raise PageError("The site sent compressed content.")
        lengths = headers.get_all("Content-Length", [])
        transfers = headers.get_all("Transfer-Encoding", [])
        if (len(lengths) > 1 or (lengths and not re.fullmatch("[0-9]{1,12}", lengths[0]))
                or (transfers and (lengths or len(transfers) != 1 or transfers[0].lower() != "chunked"))):
            raise PageError("The site sent an unsupported response format.")
        if lengths and int(lengths[0]) > limit:
            raise PageError(too_large)
        raw = response.read(limit + 1)
        if len(raw) > limit:
            raise PageError(too_large)
        if lengths and len(raw) != int(lengths[0]):
            raise PageError("The site sent an incomplete response.")
        return raw, mime, headers


def fetch(url, urls):
    raw, mime, headers = download(url, ("text/html", "text/plain"), SOURCE_LIMIT,
                                  "Only HTML and plain text pages are supported.",
                                  "Page exceeds the 512 KiB source limit.")
    charset = headers.get_content_charset("utf-8")
    if charset not in {"utf-8", "utf8", "us-ascii", "iso-8859-1", "windows-1252"}:
        raise PageError("Unsupported text encoding.")
    text = raw.decode(charset, errors="replace")
    if mime == "text/html":
        text = ReaderText(url, urls).render(text)
    text = plain_text(text)
    if not text:
        raise PageError("No readable text. Scripts and embedded media are disabled.")
    return text


def page_text(url, urls):
    try:
        return fetch(url, urls)
    except PageError as exc:
        message = str(exc)
    except (HTTPException, OSError, ValueError) as exc:
        cause = exc.reason if isinstance(exc, URLError) else exc
        if isinstance(cause, ssl.SSLCertVerificationError):
            message = "The host could not verify the site's certificate."
        elif isinstance(cause, TimeoutError):
            message = "The HTTPS request timed out."
        else:
            message = "The host could not retrieve this page over HTTPS."
    return "# Could not load page\n" + message


class WebPages:
    def __init__(self, urls):
        self.urls = tuple(urls)
        if not 1 <= len(self.urls) <= 8:
            raise ValueError("Select between one and eight web pages")
        for url in self.urls:
            validate(url)
        if len(set(self.urls)) != len(self.urls):
            raise ValueError("Choose a different URL for each web page")
        self.busy = Lock()

    def lookup(self, path):
        if path == "/web":
            entries = (f"{i}. {url}" for i, url in enumerate(self.urls, 1))
            return ("aster://web\n# Web pages\n" + "\n".join(entries)).encode("ascii")
        if not re.fullmatch(r"/web/[1-8]", path):
            return None
        index = int(path[-1]) - 1
        if index >= len(self.urls):
            return None
        url = self.urls[index]
        if not self.busy.acquire(blocking=False):
            text = "# Could not load page\nA request is in progress. Try again shortly."
        else:
            # A socket timeout alone cannot bound DNS, slow reads or parsing.
            # Keep one short-lived worker, with no URLs on its command line.
            try:
                result = subprocess.run(
                    [sys.executable, "-I", str(Path(__file__).resolve())],
                    input=json.dumps([self.urls, index]).encode("ascii"),
                    stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, timeout=DEADLINE, check=True)
                text = result.stdout.decode("ascii")
            except subprocess.TimeoutExpired:
                text = "# Could not load page\nThe HTTPS request timed out."
            except (subprocess.CalledProcessError, OSError, UnicodeError):
                text = "# Could not load page\nThe host could not read this page."
            finally:
                self.busy.release()
        body = url + "\n" + text
        if len(body) > BODY_LIMIT:
            suffix = "\n[Page shortened]"
            body = body[:BODY_LIMIT - len(suffix)] + suffix
        return body.encode("ascii")


if __name__ == "__main__":
    pages, selected = json.load(sys.stdin)
    addresses = WebPages(pages).urls
    sys.stdout.buffer.write(page_text(addresses[selected], addresses).encode("ascii"))
