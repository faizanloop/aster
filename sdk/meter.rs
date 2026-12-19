// SPDX-License-Identifier: GPL-2.0-only
//! Tiny freestanding app: render an ASCII capacity meter.
#![no_std]

extern "C" {
    fn aster_integer(fallback: i32) -> i32;
    fn aster_text(text: *const u8);
    fn aster_uint(value: u64);
}

#[no_mangle]
pub extern "C" fn app_main() -> i32 {
    let percent = unsafe { aster_integer(50) };
    if !(0..=100).contains(&percent) {
        unsafe { aster_text(b"Choose a percentage from 0 to 100.\0".as_ptr()) }
        return 1;
    }
    let mut bar = *b"..........\0";
    for cell in bar.iter_mut().take(((percent + 5) / 10) as usize) {
        *cell = b'#';
    }
    unsafe {
        aster_text(b"Meter: \0".as_ptr());
        aster_uint(percent as u64);
        aster_text(b"% [\0".as_ptr());
        aster_text(bar.as_ptr());
        aster_text(b"]\0".as_ptr());
    }
    0
}
