# SPDX-License-Identifier: GPL-2.0-only
"""Exercise the real hosted-runtime I/O gate with deterministic test handles."""
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import unittest

ROOT = Path(__file__).resolve().parents[1]
HARNESS = r"""
#include "runtime.c"
static Handle desc;
static int allowed;
static size_t checked, copied, written;
static char text[REPLY_LEN];
int fs_valid(int fd) { return fd == 1; }
Handle *fs_handle(int fd) { (void)fd; return &desc; }
int access_ok(uint64_t p, size_t n, bool write) {
    (void)p; (void)write; checked = n; return allowed;
}
int copy_from_user(void *dst, uint64_t addr, size_t n) {
    (void)addr; copied += n; memset(dst, 'x', n); return 1;
}
int copy_to_user(uint64_t addr, const void *src, size_t n) {
    (void)addr; (void)src; (void)n; return 1;
}
long fs_read(int fd, void *dst, size_t n) { (void)fd; (void)dst; (void)n; return 0; }
long fs_write(int fd, const void *src, size_t n) {
    (void)fd;
    if (!(desc.flags & 3)) return -9;
    if ((desc.mode & FT_MASK) == FT_CHR) script_output(src, n);
    written += n;
    return n;
}
int main(int argc, char **argv) {
    if (argc != 2) return 1;
    memset(text, 'x', sizeof text);
    desc.mode = FT_CHR;
    desc.flags = 1;
    copy(desc.path, "/dev/stdout", sizeof desc.path);
    allowed = 1;
    size_t len = 0;
    long result = 0;
    switch (argv[1][0]) {
    case 'a': /* A normal write still reaches console capture. */
        return !(io(1, 1, USER_LO, 200)==200 && copied==200 && written==200 && !script_output_full());
    case 'b': /* One chunk can fill capture; the remaining write doesn't copy. */
        len = sizeof bounce*4;
        return !(io(1, 1, USER_LO,len)==(long)len && checked==len &&
            copied==sizeof bounce && written==sizeof bounce && script_output_full());
    case 'c': /* Full stderr still enforces the one-MiB transfer limit. */
        copy(desc.path, "/dev/stderr", sizeof desc.path);
        script_output(text, sizeof text);
        result = io(1, 1, USER_LO, TRANSFER_LIMIT+100);
        return !(result==TRANSFER_LIMIT && checked==TRANSFER_LIMIT && !copied && !written);
    case 'd': /* Skipped copies never skip span validation. */
        script_output(text, sizeof text);
        allowed = 0;
        return !(io(1, 1, USER_LO, 200)==-14 && checked==200 && !copied && !written);
    case 'e': /* Other writable handles still receive bytes. */
        script_output(text, sizeof text);
        desc.mode = FT_REG;
        return !(io(1, 1, USER_LO, 200)==200 && copied==200 && written==200);
    case 'f': /* A read-only or invalid descriptor is not a discard sink. */
        script_output(text, sizeof text);
        desc.flags = 0;
        return !(io(1, 1, USER_LO, 200)==-9 && io(1, 9, USER_LO, 200)==-9 && !written);
    }
    return 2;
}
"""


class RuntimeIO(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        tmp = TemporaryDirectory()
        cls.addClassCleanup(tmp.cleanup)
        stub = Path(tmp.name) / "runtime_io.c"
        stub.write_text(HARNESS)
        cls.exe = Path(tmp.name) / "runtime-io"
        subprocess.run([os.environ.get("CC", "cc"), "-std=gnu11", "-O2", "-Wall", "-Wextra",
                        "-Werror", "-ffreestanding", "-ffunction-sections", "-fdata-sections",
                        "-Wl,--gc-sections", f"-I{ROOT / 'kernel'}", f"-I{ROOT / 'include'}",
                        str(stub), str(ROOT / "kernel/services.c"), str(ROOT / "include/common.c"),
                        "-o", str(cls.exe)], check=True)

    def test_capture_limits_preserve_access_checks(self):
        for case in "abcdef":
            with self.subTest(case=case):
                subprocess.run([self.exe, case], check=True)


if __name__ == "__main__":
    unittest.main()
