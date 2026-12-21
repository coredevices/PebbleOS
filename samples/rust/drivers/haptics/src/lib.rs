// SPDX-FileCopyrightText: 2026 Core Devices LLC
// SPDX-License-Identifier: Apache-2.0

#![no_std]

use core::time::Duration;

use pebbleos::drivers::haptics::{AMPLITUDE_MAX, Haptics, Primitive};
use pebbleos::{Result, println, thread};

const PULSE: Duration = Duration::from_millis(200);
const GAP: Duration = Duration::from_millis(300);

#[pebbleos::main]
fn main() -> Result<()> {
    let haptics = Haptics::board();

    for amplitude in [AMPLITUDE_MAX, 60, 30] {
        haptics.on(amplitude)?;
        thread::sleep(PULSE);
        haptics.off()?;

        println!("haptics: pulse at {amplitude}");
        thread::sleep(GAP);
    }

    for primitive in Primitive::ALL {
        if !haptics.has(primitive) {
            continue;
        }

        // It ends by itself, after the time it returns.
        let duration = haptics.play(primitive, AMPLITUDE_MAX)?;
        println!("haptics: {primitive:?}, {} ms", duration.as_millis());
        thread::sleep(duration + GAP);
    }

    println!("Sample done");

    Ok(())
}
