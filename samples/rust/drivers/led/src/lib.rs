// SPDX-FileCopyrightText: 2026 Core Devices LLC
// SPDX-License-Identifier: Apache-2.0

#![no_std]

use core::time::Duration;

use pebbleos::drivers::led::{BRIGHTNESS_MAX, Led};
use pebbleos::{Result, println, thread};

const BLINKS: u32 = 5;
const HALF_PERIOD: Duration = Duration::from_millis(500);

#[pebbleos::main]
fn main() -> Result<()> {
    let led = Led::status();

    for _ in 0..BLINKS {
        led.set(BRIGHTNESS_MAX, 0xffffff)?;
        println!("led: on");
        thread::sleep(HALF_PERIOD);

        led.set(0, 0)?;
        println!("led: off");
        thread::sleep(HALF_PERIOD);
    }

    println!("led: blinked {BLINKS} times");

    // An LED of a single color ignores it, and stays on.
    for (name, rgb) in [("red", 0xff0000), ("green", 0x00ff00), ("blue", 0x0000ff)] {
        led.set(BRIGHTNESS_MAX, rgb)?;
        println!("led: {name}");
        thread::sleep(HALF_PERIOD * 2);
    }
    led.set(0, 0)?;

    println!("Sample done");

    Ok(())
}
