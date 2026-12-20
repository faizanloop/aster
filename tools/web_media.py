# SPDX-License-Identifier: GPL-2.0-only
"""Build a session-only library from trusted HTTPS media chosen at launch."""
import json
import os
from pathlib import Path
import signal
import subprocess
import sys
from tempfile import TemporaryDirectory

if __package__:
    from . import media, web_pages
else:
    if __name__ == "__main__":  # -I omits the script directory.
        sys.path.insert(0, str(Path(__file__).resolve().parent))
    import media
    import web_pages

FILE_LIMIT = 32 << 20
TOTAL_LIMIT = 64 << 20
FETCH_SECONDS = 20
TYPES = {
    "image/png": (".png", (b"\x89PNG\r\n\x1a\n",)),
    "image/jpeg": (".jpg", (b"\xff\xd8\xff",)),
    "image/bmp": (".bmp", (b"BM",)),
    "image/gif": (".gif", (b"GIF87a", b"GIF89a")),
    "image/webp": (".webp", (b"RIFF",)),
    "video/mp4": (".mp4", (b"ftyp",)),
    "video/webm": (".webm", (b"\x1a\x45\xdf\xa3",)),
}


def fetch(url, limit):
    if not 1 <= limit <= FILE_LIMIT:
        raise ValueError("Invalid media size limit.")
    raw, mime, _ = web_pages.download(
        url, TYPES, limit, "Choose a direct supported image or video URL.",
        "Media exceeds the 32 MiB file or 64 MiB total limit.")
    # Use the response type to select the decoder. Ignore URL basenames,
    # Content-Disposition and any paths embedded in the remote file.
    extension, magic = TYPES[mime]
    start = 4 if mime == "video/mp4" else 0
    if (not raw.startswith(magic, start)
            or (mime == "image/webp" and raw[8:12] != b"WEBP")):
        raise web_pages.PageError("Media signature does not match the response type.")
    return extension, raw


def retrieve(url, limit):
    # The socket timeout cannot bound DNS or slow reads. Discard transport
    # diagnostics and keep the URL off the worker's command line.
    try:
        result = subprocess.run(
            [sys.executable, "-I", str(Path(__file__).resolve())],
            input=json.dumps([url, limit]).encode("ascii"), stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL, timeout=FETCH_SECONDS, check=True)
    except subprocess.TimeoutExpired as exc:
        raise ValueError("HTTPS media download timed out.") from exc
    except (subprocess.CalledProcessError, OSError) as exc:
        raise ValueError("Could not download media over verified HTTPS.") from exc
    label, _, raw = result.stdout.partition(b"\n")
    if label == b"error":
        raise ValueError(raw.decode("ascii"))
    extension = label.decode("ascii")
    if extension not in {suffix for suffix, _ in TYPES.values()} or not 0 < len(raw) <= limit:
        raise ValueError("Invalid media download.")
    return extension, raw


def convert(pending, paths):
    # The ordinary importer's forced decoders, descriptor-only FFmpeg input
    # and pixel/frame limits apply. Also cap the entire conversion job here.
    command = [sys.executable, str(Path(media.__file__).resolve()), "create",
               str(pending), *map(str, paths)]
    with subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                          stderr=subprocess.DEVNULL, start_new_session=os.name == "posix") as worker:
        try:
            status = worker.wait(timeout=150)
        except (subprocess.TimeoutExpired, KeyboardInterrupt) as exc:
            if os.name == "posix":
                try:
                    os.killpg(worker.pid, signal.SIGKILL)  # Also stop an active codec.
                except ProcessLookupError:
                    pass
            else:
                worker.kill()
            if isinstance(exc, KeyboardInterrupt):
                raise
            raise ValueError("Web media conversion exceeded 150 seconds.") from exc
    if status:
        raise ValueError("Could not decode web media. Check files, size limits, Pillow and FFmpeg fd support.")
    media.validate(pending)


def prepare(urls, directory):
    """Return an attached-library path inside the launcher's temporary directory."""
    if not 1 <= len(urls) <= 8:
        raise ValueError("Choose one to eight direct HTTPS media URLs.")
    for url in urls:
        web_pages.validate(url)
    if len(set(urls)) != len(urls):
        raise ValueError("Choose a different URL for each media item.")
    library = directory / "Web.disk"
    if os.path.lexists(library):
        raise FileExistsError("Choose an unused session folder.")
    with TemporaryDirectory(dir=directory) as folder:
        paths = []
        remaining = TOTAL_LIMIT
        for index, url in enumerate(urls, 1):
            if not remaining:
                raise ValueError("HTTPS media exceeds the 64 MiB total limit.")
            try:
                extension, raw = retrieve(url, min(FILE_LIMIT, remaining))
            except ValueError as exc:
                raise ValueError(f"Web media {index}: {exc}") from exc
            path = Path(folder) / f"Web-{index}{extension}"
            with path.open("xb") as dest:
                dest.write(raw)
            remaining -= len(raw)
            del raw
            paths.append(path)
        pending = Path(folder) / "converted.disk"
        convert(pending, paths)
        if os.name == "nt":
            os.rename(pending, library)
        else:
            os.link(pending, library)
    return library


if __name__ == "__main__":
    address, budget = json.load(sys.stdin)
    try:
        suffix, data = fetch(address, budget)
    except web_pages.PageError as error:
        sys.stdout.buffer.write(b"error\n" + str(error).encode("ascii"))
    else:
        sys.stdout.buffer.write(suffix.encode("ascii") + b"\n")
        sys.stdout.buffer.write(data)
