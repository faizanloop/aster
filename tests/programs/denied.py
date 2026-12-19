# SPDX-License-Identifier: GPL-2.0-only
import os
import socket
from pathlib import Path

blocked = []
for target in ("/dev/mem", "/etc/passwd", "/work/../../home", "/bin/python3"):
    try:
        Path(target).write_bytes(b"test")
    except OSError:
        blocked.append(target)
assert len(blocked) == 4
for domain in (socket.AF_INET, socket.AF_INET6):
    try:
        socket.socket(domain, socket.SOCK_STREAM)
        raise AssertionError("network available")
    except OSError:
        blocked.append(domain)
p = Path("readonly")
p.write_text("before")
p.chmod(0o400)
try:
    p.write_text("changed")
except PermissionError:
    blocked.append(p)
with p.open("r") as r:
    try:
        os.ftruncate(r.fileno(), 2)
    except OSError:
        blocked.append("truncate")
print("denied", len(blocked), p.read_text())
