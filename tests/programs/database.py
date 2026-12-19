# SPDX-License-Identifier: GPL-2.0-only
import sqlite3
import bz2
import lzma
import zlib
import io
import zipfile

cx = sqlite3.connect("readings.db")
with cx:
    cx.execute("CREATE TABLE readings (day INT PRIMARY KEY, n INT)")
    cx.executemany("INSERT INTO readings VALUES (?, ?)", [(n, n ** 3) for n in range(10)])
try:
    with cx:
        cx.execute("INSERT INTO readings VALUES (12, 762)")
        cx.execute("INSERT INTO readings VALUES (12, 425)")
except sqlite3.IntegrityError:
    pass
cx.close()
cx = sqlite3.connect("readings.db")
n, total = cx.execute("SELECT count(*),sum(n) FROM readings").fetchone()
assert n == 10 and total == 2025
print("SQLite", sqlite3.sqlite_version, n, total)
cx.close()

data = bytes(range(256)) * 8
for algo in (bz2, lzma, zlib):
    assert algo.decompress(algo.compress(data)) == data
buf = io.BytesIO()
with zipfile.ZipFile(buf, "w", compression=zipfile.ZIP_LZMA) as z:
    z.writestr("data", data)
assert zipfile.ZipFile(buf).read("data") == data
print("decompressed", len(data), "bytes")
