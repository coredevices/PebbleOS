// SPDX-FileCopyrightText: 2026 Core Devices LLC
// SPDX-License-Identifier: Apache-2.0

#![no_std]

use core::time::Duration;

use pebbleos::drivers::als::{Als, LEVEL_MAX};
use pebbleos::{Result, println, thread};

const READS: u32 = 5;
const PERIOD: Duration = Duration::from_secs(1);

#[pebbleos::main]
fn main() -> Result<()> {
    let als = Als::board();
    let lux = als.has_lux();

    println!(
        "als: levels 0 to {LEVEL_MAX}, lux: {}",
        if lux { "yes" } else { "no" }
    );

    // Priming lets sensors that sample continuously start before the first
    // read. The guard releases the sensor on return, also on an error.
    let _primed = als.prime()?;

    for _ in 0..READS {
        thread::sleep(PERIOD);

        // Uncalibrated sensors return the level unchanged.
        let level = als.read()?;
        println!(
            "als: level {level}, {} {}",
            als.to_lux(level),
            if lux { "lux" } else { "counts" }
        );
    }

    println!("Sample done");

    Ok(())
}
