# SPDX-License-Identifier: GPL-2.0-only
import fcntl
import os
import shutil
import tempfile
from pathlib import Path

with tempfile.TemporaryDirectory() as temp:
    root = Path(temp)
    path = root / "data.bin"
    path.write_bytes(b"abcdef")
    with path.open("rb", buffering=0) as fp:
        alias = os.dup(fp.fileno())
        assert [fp.read(2), os.read(alias, 2), fp.read(2)] == [b"ab", b"cd", b"ef"]
        assert not os.get_inheritable(alias)
        assert fcntl.fcntl(alias, fcntl.F_GETFD) == fcntl.FD_CLOEXEC
        path.unlink()
        assert not os.fstat(alias).st_nlink
        os.close(alias)
    for i in range(200):
        fd = os.open(path, os.O_CREAT | os.O_RDWR)
        path.unlink()
        os.close(fd)
    original = root / "old"
    sub = original / "nest"
    sub.mkdir(parents=True)
    (sub / "text").write_text("kept")
    handle = os.open(sub, os.O_DIRECTORY)
    dest = root / "renamed"
    original.rename(dest)
    assert os.listdir(handle) == ["text"]
    os.close(handle)
    assert (dest / "nest" / "text").read_text() == "kept"
    try:
        dest.rename(dest / "nest" / "cycle")
        raise AssertionError("directory cycle")
    except OSError:
        pass
    data = bytes(range(223)) * 707
    path.write_bytes(data)
    other = root / "copy"
    shutil.copyfile(path, other)
    assert other.read_bytes() == data
    with path.open("rb") as f, other.open("w+b") as g:
        g.write(b"first")
        g.flush()
        n = os.copy_file_range(f.fileno(), g.fileno(), 9, offset_src=71, offset_dst=10)
        assert (n, f.tell(), g.tell()) == (9, 0, 5)
        g.seek(0)
        assert g.read() == b"first" + bytes(5) + b"GHIJKLMNO"
        os.posix_fallocate(g.fileno(), 0, 2048)
        assert os.fstat(g.fileno()).st_size == 2048
    for d in (root, Path("/"), Path("/work"), Path("/dev")):
        names = os.listdir(d)
        assert len(names) == len(set(names))
    assert {"tmp", "work", "dev"} <= set(os.listdir("/"))
assert not root.exists()
print("scratch", len(data), shutil.disk_usage("/work").total)
