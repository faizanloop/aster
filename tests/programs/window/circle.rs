// SPDX-License-Identifier: GPL-2.0-only
include!("/usr/lib/aster.rs");
use aster::{Canvas,Event};
fn main() -> std::io::Result<()> {
    let mut canvas=Canvas::new()?;
    canvas.clear(0xffeadc);
    canvas.rect(22,32,436,208,0xffffff);
    canvas.circle(65,72,18,0xf57b39);
    let total:i32=(1..25).filter(|n| n%2==1).sum();
    canvas.text(97,64,&format!("Total: {total}"),0x12213a,aster::HEADING);
    canvas.present()?;
    loop {
        if let Event::Key{key,..}=canvas.next_event()? {
            println!("Rust received {key}");
            return Ok(());
        }
    }
}
