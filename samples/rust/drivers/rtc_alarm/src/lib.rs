// SPDX-FileCopyrightText: 2026 Core Devices LLC
// SPDX-License-Identifier: Apache-2.0

#![no_std]

use core::time::Duration;

use pebbleos::drivers::rtc::{Alarm, Rtc};
use pebbleos::sync::Semaphore;
use pebbleos::{Result, println};

const ALARM_S: i64 = 3;

// The alarm calls its function from an interrupt: it only wakes main().
static ALARM: Alarm<Semaphore> = Alarm::new(|alarm| alarm.give(), Semaphore::new(0, 1));

#[pebbleos::main]
fn main() -> Result<()> {
    let rtc = Rtc::board();
    let start = rtc.time()?;

    rtc.set_alarm(start + ALARM_S, &ALARM)?;
    println!("rtc: alarm armed for {ALARM_S} s from now");

    ALARM.take(Duration::from_secs(ALARM_S as u64 + 2))?;

    println!("rtc: alarm fired after {} s", rtc.time()? - start);
    println!("Sample done");

    Ok(())
}
