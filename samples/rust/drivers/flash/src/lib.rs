// SPDX-FileCopyrightText: 2026 Core Devices LLC
// SPDX-License-Identifier: Apache-2.0

#![no_std]

use pebbleos::drivers::flash::Flash;
use pebbleos::time::Instant;
use pebbleos::{Result, println};

const CHUNK: usize = 256;
const CHECK_LEN: u32 = 64 * 1024;

// Only reads: the flash holds the board's firmware and data, and has no area a
// sample may erase. That is also why write() and erase() are unsafe.
#[pebbleos::main]
fn main() -> Result<()> {
    let flash = Flash::board();
    let geo = flash.geometry();
    let len = CHECK_LEN.min(geo.size);

    println!(
        "flash: {} KiB, pages of {} bytes",
        geo.size / 1024,
        geo.page_size
    );
    println!(
        "flash: erases {} KiB sectors and {} KiB subsectors",
        geo.sector_size / 1024,
        geo.subsector_size / 1024
    );

    // Addresses are offsets from the first byte of the flash.
    let mut buf = [0; CHUNK];
    let mut crc = 0;
    let start = Instant::now();
    for addr in (0..len).step_by(CHUNK) {
        flash.read(addr, &mut buf)?;
        crc = crc32(crc, &buf);
    }
    println!(
        "flash: read {} KiB in {} ms",
        len / 1024,
        start.elapsed().as_millis()
    );
    println!("flash: CRC-32 {crc:#010x}");

    // The class can checksum a range itself, without a buffer of the caller.
    println!(
        "flash: the same as the class computes: {}",
        yes_no(flash.crc32(0, len as usize)? == crc)
    );

    println!(
        "flash: last subsector erased: {}",
        yes_no(flash.is_erased(geo.size - geo.subsector_size, geo.subsector_size as usize))
    );

    println!("Sample done");

    Ok(())
}

fn crc32(crc: u32, data: &[u8]) -> u32 {
    !data.iter().fold(!crc, |crc, byte| {
        (0..8).fold(crc ^ u32::from(*byte), |crc, _| {
            (crc >> 1) ^ (0xedb88320 & (crc & 1).wrapping_neg())
        })
    })
}

fn yes_no(b: bool) -> &'static str {
    if b { "yes" } else { "no" }
}
