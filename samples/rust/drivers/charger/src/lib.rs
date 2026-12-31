// SPDX-FileCopyrightText: 2026 Core Devices LLC
// SPDX-License-Identifier: Apache-2.0

#![no_std]

use core::sync::atomic::{AtomicU32, Ordering};
use core::time::Duration;

use pebbleos::drivers::charger::{Charger, Listener};
use pebbleos::{Result, println, thread};

const READS: u32 = 5;
const PERIOD: Duration = Duration::from_secs(1);

// Called from a thread whenever external power comes or goes, with the count
// it holds.
static LISTENER: Listener<AtomicU32> = Listener::new(online_changed, AtomicU32::new(0));

fn online_changed(changes: &'static Listener<AtomicU32>, charger: Charger) {
    changes.fetch_add(1, Ordering::Relaxed);
    println!(
        "charger: external power {}",
        if charger.is_online().unwrap_or(false) {
            "connected"
        } else {
            "removed"
        }
    );
}

fn run(charger: Charger) -> Result<()> {
    charger.enable(true)?;
    println!("charger: charging enabled");

    for _ in 0..READS {
        let meas = charger.measurements()?;
        println!(
            "charger: {} mV, {} uA, {} mC",
            meas.voltage_mv, meas.current_ua, meas.temp_mc
        );
        println!(
            "charger: external power {}, charge {:?}",
            if charger.is_online()? {
                "present"
            } else {
                "absent"
            },
            charger.status()?
        );
        thread::sleep(PERIOD);
    }

    Ok(())
}

#[pebbleos::main]
fn main() -> Result<()> {
    let charger = Charger::board();

    charger.add_listener(&LISTENER)?;
    let result = run(charger);
    LISTENER.remove();

    charger.enable(false)?;
    println!("charger: charging disabled");
    result?;

    println!(
        "charger: external power changed {} times",
        LISTENER.load(Ordering::Relaxed)
    );
    println!("Sample done");

    Ok(())
}
