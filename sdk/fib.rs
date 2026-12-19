// SPDX-License-Identifier: GPL-2.0-only
#![no_std]

extern "C" {
    fn aster_integer(fallback: i32) -> i32;
    fn aster_text(s: *const u8);
    fn aster_uint(value: u64);
}

fn fibonacci(n: i32) -> u64 {
    let (mut a, mut b) = (0u64, 1u64);
    for _ in 0..n {
        (a, b) = (b, a.wrapping_add(b));
    }
    a
}

#[no_mangle]
pub extern "C" fn app_main() -> i32 {
    // All text pointers passed over the C boundary are NUL terminated.
    let n = unsafe { aster_integer(10) };
    if !(0..=92).contains(&n) {
        unsafe { aster_text(b"Use app rust with a number from 0 to 92\0".as_ptr()) };
        return 1;
    }
    let result = fibonacci(n);
    unsafe {
        aster_text(b"Rust Fibonacci = \0".as_ptr());
        aster_uint(result);
    }
    0
}
