// SPDX-FileCopyrightText: 2026 Core Devices LLC
// SPDX-License-Identifier: Apache-2.0

#![no_std]

use pebbleos::drivers::rng::Rng;
use pebbleos::{Result, println};

const WORDS: u32 = 4;
const STATS_WORDS: u32 = 1000;

#[pebbleos::main]
fn main() -> Result<()> {
    let rng = Rng::board();

    for _ in 0..WORDS {
        println!("rng: {:#010x}", rng.next_u32()?);
    }

    // A good source sets about half of the bits, and does not repeat itself.
    let mut ones = 0;
    let mut repeats = 0;
    let mut prev = None;
    for _ in 0..STATS_WORDS {
        let word = rng.next_u32()?;
        if prev == Some(word) {
            repeats += 1;
        }
        ones += word.count_ones();
        prev = Some(word);
    }

    println!(
        "rng: {STATS_WORDS} words, {repeats} repeated, {} per mille of the bits set",
        ones * 1000 / (STATS_WORDS * u32::BITS)
    );

    println!("Sample done");

    Ok(())
}
