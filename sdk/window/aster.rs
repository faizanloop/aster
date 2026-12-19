// SPDX-License-Identifier: GPL-2.0-only
// Include at the crate root with include!("/usr/lib/aster.rs"); and use aster::Canvas.
#[allow(dead_code)]
pub mod aster {
    use std::fs::{self, File, OpenOptions};
    use std::io::{self, Read, Write};

    pub const WIDTH: usize = 480;
    pub const HEIGHT: usize = 272;
    pub const SMALL: usize = 0;
    pub const BODY: usize = 1;
    pub const BOLD: usize = 2;
    pub const LABEL: usize = 3;
    pub const HEADING: usize = 4;
    pub const TITLE: usize = 5;
    pub const MONO: usize = 6;
    pub const CODE: usize = 7;
    pub const SHIFT: u32 = 1;
    pub const CONTROL: u32 = 2;
    pub const ALT: u32 = 4;

    #[derive(Debug, Clone, Copy)]
    pub enum Event {
        Idle,
        Key { key: u32, modifiers: u32 },
        Click { x: i32, y: i32 },
    }

    pub struct Canvas {
        io: File,
        pixels: Vec<u32>,
        fonts: Vec<u8>,
    }

    impl Canvas {
        pub fn new() -> io::Result<Self> {
            let io = OpenOptions::new().read(true).write(true).open("/dev/aster")?;
            let fonts = fs::read("/lib/aster-fonts.bin")?;
            Ok(Self { io, pixels: vec![0; WIDTH * HEIGHT], fonts })
        }

        pub fn pixels(&mut self) -> &mut [u32] { &mut self.pixels }

        pub fn clear(&mut self, color: u32) {
            self.pixels.fill(color & 0xffffff);
        }

        pub fn rect(&mut self, x: i32, y: i32, w: i32, h: i32, color: u32) {
            let a = x.max(0) as usize;
            let b = x.saturating_add(w).clamp(0, WIDTH as i32) as usize;
            if a >= b {return}
            for j in y.max(0)..y.saturating_add(h).min(HEIGHT as i32) {
                let p = j as usize * WIDTH;
                self.pixels[p+a..p+b].fill(color & 0xffffff);
            }
        }

        pub fn circle(&mut self, x: i32, y: i32, radius: i32, color: u32) {
            if radius < 0 {return}
            for j in y.saturating_sub(radius).max(0)..=y.saturating_add(radius).min(HEIGHT as i32 - 1) {
                let dy = (j - y) as i64;
                let dx = ((radius as i64 * radius as i64 - dy * dy) as f64).sqrt() as i32;
                let left = x.saturating_sub(dx).max(0);
                let right = x.saturating_add(dx).min(WIDTH as i32-1);
                if left <= right { self.rect(left, j, right - left + 1, 1, color) }
            }
        }

        pub fn text(&mut self, mut x: i32, y: i32, text: &str, color: u32, font: usize) -> i32 {
            let src = &self.fonts;
            for ch in text.chars() {
                if x >= WIDTH as i32 {break}
                let ch = if (' '..='~').contains(&ch) {ch as usize} else {63};
                let g = ((font & 7)*95 + ch - 32)*8;
                let off = u32::from_le_bytes(src[g..g+4].try_into().unwrap()) as usize;
                let ox = x as i64 + src[g+4] as i8 as i64;
                let oy = y as i64 + src[g+5] as i8 as i64;
                let w = src[g+6] as usize;
                let h = src[g+7] as usize;
                for j in 0..h {
                    let py = (oy + j as i64) as usize;
                    if py >= HEIGHT {continue}
                    for i in 0..w {
                        let px = (ox + i as i64) as usize;
                        if px >= WIDTH {continue}
                        let bit = j*w + i;
                        let byte = src[off + 1 + bit/2];
                        let a = (if bit & 1 == 0 {byte >> 4} else {byte & 15}) as u32 * 17;
                        if a == 0 {continue}
                        let p = &mut self.pixels[py*WIDTH+px];
                        if a == 255 {*p = color & 0xffffff}
                        else {
                            let u = 256 - a;
                            let rb = ((*p & 0xff00ff)*u + (color & 0xff00ff)*a) & 0xff00ff00;
                            let green = ((*p & 0xff00)*u + (color & 0xff00)*a) & 0xff0000;
                            *p = (rb | green) >> 8;
                        }
                    }
                }
                x += src[off] as i32;
            }
            x
        }

        #[cfg(target_endian="little")]
        pub fn present(&mut self) -> io::Result<()> {
            // SAFETY: a [u32] has no padding or uninitialised bytes. The
            // immutable borrow lasts through write_all. The user's API can
            // never resize the frame, and Aster defines pixels as little-endian.
            let buf = unsafe {
                std::slice::from_raw_parts(self.pixels.as_ptr().cast::<u8>(), self.pixels.len() * 4)
            };
            self.io.write_all(buf)
        }

        pub fn next_event(&mut self) -> io::Result<Event> {
            let mut record = [0; 20];
            self.io.read_exact(&mut record)?;
            let field = |i: usize| u32::from_le_bytes(record[i*4..i*4+4].try_into().unwrap());
            Ok(match field(0) {
                1 => Event::Key {key: field(1), modifiers: field(2)},
                2 => Event::Click {x: field(3) as i32, y: field(4) as i32},
                _ => Event::Idle,
            })
        }
    }
}
