# SPDX-License-Identifier: GPL-2.0-only
import csv
import hmac
import io
import json
import hashlib
import mmap
import os
import resource
import secrets
import ssl
import sys
import sysconfig
from fractions import Fraction
from concurrent.futures import ThreadPoolExecutor

assert sys.platform == "aster" and os.uname().sysname == "Aster"
print("CPython", sysconfig.get_python_version(), os.uname().sysname)
assert len(secrets.token_bytes(59)) == 59 and ssl.RAND_status()
derived = hashlib.pbkdf2_hmac("sha256", b"sample", b"salt", 4096)
assert hmac.compare_digest(derived.hex(), "f14ab4788b57e612644b71f857ff58a6c417c545739e231ae00547d35212b8c1")
assert Fraction(1, 8) + Fraction(7, 32) == Fraction(11, 32)
rows = list(csv.DictReader(io.StringIO("a,b\n1,2\n9,3\n")))
assert json.loads(json.dumps(rows)) == [{"a": "1", "b": "2"}, {"a": "9", "b": "3"}]
with mmap.mmap(-1, 20000, flags=mmap.MAP_PRIVATE) as region:
    region[1234:1237] = b"abc"
    region.resize(45000)
    region.resize(2050)
    assert region[1234:1237] == b"abc"
data = bytearray()
for i in range(520):
    data += bytes([i % 256]) * 21123
assert all(data[j*21123] == j % 256 for j in range(520))
assert resource.getrusage(resource.RUSAGE_SELF).ru_maxrss > 1000
assert 0 <= os.times().user < 60
with ThreadPoolExecutor(3) as pool:
    total = sum(pool.map(lambda n: n*n, (31, 41, 59, 26, 53, 58, 97)))
print("pool", total, "buffer", len(data))
