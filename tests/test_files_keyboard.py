# SPDX-License-Identifier: GPL-2.0-only
"""Exercise the production Files selection and keyboard code as a C unit."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
HARNESS = r'''
#include "user/apps.c"

Window win[APPS];
static int action, argument, notices;
void notify(const char *message) { if (*message) notices++; }
void request(int code, int arg) {
    action = code;
    argument = arg;
}

#define CHECK(test) if (!(test)) return __LINE__
int main(void) {
    win[FILES].bounds.h = 456;
    files_count = 20;
    const int page = file_capacity();
    CHECK(page == 6);

    files_key(10, 0);
    CHECK(!action && choice == -1);
    files_key(K_DOWN, 0);
    CHECK(choice == 0 && first_file == 0);
    files_key(K_PGDN, 0);
    CHECK(choice == page && first_file == 1);
    files_key(K_END, 0);
    CHECK(choice == 19 && first_file == 20 - page);
    files_key(10, 0);
    CHECK(action == LOAD_DOC && argument == 19);

    files_key(K_HOME, 0);
    CHECK(choice == 0 && first_file == 0);
    files_key('d', CONTROL);
    CHECK(action == DUPLICATE_FILE && argument == 0);
    files_key('r', CONTROL);
    CHECK(action == RENAME_DOC && argument == 0);
    files_key(K_DEL, 0);
    CHECK(action == REMOVE_DOC && argument == 0);
    files_key('z', CONTROL);
    CHECK(action == RESTORE_FILE);
    files_key(K_END, ALT);
    CHECK(choice == 0);

    first_file = 5;
    choice = -1;
    files_key(K_DOWN, 0);
    CHECK(choice == 5 && first_file == 5);
    files_key(K_PGUP, 0);
    CHECK(choice == 0 && first_file == 0);
    copy(directory[19].name, "Report.txt", sizeof directory[19].name);
    action = 0;
    files_key('/', 0);
    files_key('x', 0);
    files_key(10, 0);
    files_key(K_DEL, 0);
    files_key('r', CONTROL);
    CHECK(file_jump && notices == 1 && choice == 0 && !action);
    files_key(8, 0);
    files_key('r', 0);
    files_key('E', SHIFT);
    files_key(10, 0);
    CHECK(!file_jump && choice == 19 && first_file == 20 - page && !action);
    files_key(10, 0);
    CHECK(action == LOAD_DOC && argument == 19);
    files_key('/', 0);
    files_key('x', 0);
    files_key(27, 0);
    CHECK(!file_jump && choice == 19);
    files_count = 0;
    files_focus(0, page);
    CHECK(choice == -1 && first_file == 0);
    return 0;
}
'''


class FilesKeyboard(unittest.TestCase):
    def test_navigation_and_action_targets(self):
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / "keyboard.c"
            src.write_text(HARNESS)
            binary = src.with_suffix("")
            subprocess.run(
                [os.environ.get("CC", "cc"), "-std=gnu11", "-ffreestanding",
                 "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
                 "-I", str(ROOT), "-I", str(ROOT / "include"), str(src), str(ROOT / "include/common.c"), "-o", str(binary)],
                check=True,
            )
            result = subprocess.run([binary])
            self.assertEqual(result.returncode, 0, f"C assertion at line {result.returncode}")


if __name__ == "__main__":
    unittest.main()
