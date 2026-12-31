// SPDX-FileCopyrightText: 2026 Core Devices LLC
// SPDX-License-Identifier: Apache-2.0

#![no_std]

use core::time::Duration;

use pebbleos::drivers::backlight::{BRIGHTNESS_MAX, Backlight};
use pebbleos::{Errno, Result, println, thread};

const STEP: usize = 5;
const STEP_TIME: Duration = Duration::from_millis(50);

const COLORS: [u32; 4] = [0xff0000, 0x00ff00, 0x0000ff, 0xffffff];

#[pebbleos::main]
fn main() -> Result<()> {
    let backlight = Backlight::board();

    // Brightness goes from 0, off, to BRIGHTNESS_MAX.
    for brightness in (0..=BRIGHTNESS_MAX).step_by(STEP) {
        backlight.set_brightness(brightness)?;
        thread::sleep(STEP_TIME);
    }
    println!("backlight: ramped up to {BRIGHTNESS_MAX}");

    for brightness in (0..=BRIGHTNESS_MAX).rev().step_by(STEP) {
        backlight.set_brightness(brightness)?;
        thread::sleep(STEP_TIME);
    }
    println!("backlight: ramped down to 0");

    backlight.set_brightness(BRIGHTNESS_MAX)?;
    for color in COLORS {
        match backlight.set_color(color) {
            Err(Errno::ENOTSUP) => {
                println!("backlight: no color");
                break;
            }
            result => result?,
        }
        println!("backlight: color {:#x}", backlight.color());
        thread::sleep(Duration::from_millis(500));
    }

    backlight.set_brightness(0)?;
    println!("backlight: off");

    println!("Sample done");

    Ok(())
}
