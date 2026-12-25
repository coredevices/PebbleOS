// SPDX-FileCopyrightText: 2026 Core Devices LLC
// SPDX-License-Identifier: Apache-2.0

#![no_std]

use core::time::Duration;

use pebbleos::drivers::rtc::Rtc;
use pebbleos::{Result, println, thread};

// 2026-01-01 00:00:00 UTC
const SAMPLE_TIME: i64 = 1767225600;
const WAIT_S: i64 = 2;

#[pebbleos::main]
fn main() -> Result<()> {
    let rtc = Rtc::board();

    // The RTC counts UTC seconds since the epoch, through resets.
    let saved = rtc.time()?;
    println!("rtc: now {saved}");

    rtc.set_time(SAMPLE_TIME)?;
    println!("rtc: set to {SAMPLE_TIME}");

    thread::sleep(Duration::from_secs(WAIT_S as u64));

    let elapsed = rtc.time()? - SAMPLE_TIME;
    println!(
        "rtc: {WAIT_S} s later it counted on: {}",
        if (WAIT_S - 1..=WAIT_S + 1).contains(&elapsed) {
            "yes"
        } else {
            "no"
        }
    );

    // Put the time back, plus the time it spent on the sample date.
    rtc.set_time(saved + elapsed)?;
    println!("rtc: restored");

    println!("Sample done");

    Ok(())
}
