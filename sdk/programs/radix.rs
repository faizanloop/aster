// SPDX-License-Identifier: GPL-2.0-only
#![no_std]

extern "C" {
    fn aster_integer(fallback: i32) -> i32;
    fn aster_text(s: *const u8);
    fn aster_uint(n: u64);
}
fn put(s: &[u8]) {
    // This small SDK uses NUL-terminated ASCII.
    unsafe { aster_text(s.as_ptr()); }
}
fn digits(n: u32, width: u32) {
    let mut seen = false;
    for i in (0..(32 / width)).rev() {
        let d = ((n >> (width * i)) & ((1 << width) - 1)) as u8;
        if d != 0 || seen || i == 0 {
            seen = true;
            let code = if d < 10 { b'0' + d } else { b'A' + (d-10) };
            put(&[code,0]);
        }
    }
}
#[no_mangle]
pub extern "C" fn app_main() -> i32 {
    let n = unsafe {aster_integer(0)};
    if n < 0 {
        put(b"Enter a nonnegative integer\0");
        return 1;
    }
    unsafe { aster_uint(n as u64); }
    put(b" = 0x\0");
    digits(n as u32,4);
    put(b" = 0b\0");
    digits(n as u32,1);
    0
}
