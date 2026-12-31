// SPDX-FileCopyrightText: 2026 Core Devices LLC
// SPDX-License-Identifier: Apache-2.0

#![no_std]

use core::fmt;

use pebbleos::drivers::sensor::{Sensor, Type};
use pebbleos::{print, println};

// Values are asked for at 1000 times the unit printed, which gets 3 decimals.
const TYPES: [(Type, &str, &str, u32); 5] = [
    (Type::Accel, "accelerometer", "m/s2", 1000),
    (Type::AnglVel, "gyroscope", "rad/s", 1000),
    (Type::Magn, "magnetometer", "uT", 1_000_000_000),
    (Type::Temp, "thermometer", "C", 1000),
    (Type::Pressure, "barometer", "kPa", 1),
];

struct Milli(i32);

impl fmt::Display for Milli {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        let sign = if self.0 < 0 { "-" } else { "" };
        let abs = self.0.unsigned_abs();
        write!(f, "{sign}{}.{:03}", abs / 1000, abs % 1000)
    }
}

#[pebbleos::main]
fn main() {
    let mut count = 0;

    // Every sensor the board describes, whether a role points at it or not.
    for sensor in Sensor::all() {
        let name = sensor.name();

        count += 1;
        if !sensor.is_ready() {
            println!("{name}: not ready");
            continue;
        }

        for (ty, what, unit, scale) in TYPES {
            if !sensor.has_type(ty) {
                continue;
            }

            // A type is its whole vector, or its plain channel.
            match sensor.read(ty, scale) {
                Ok(reading) => {
                    print!("{name}: {what}:");
                    for value in reading.values() {
                        print!(" {}", Milli(*value));
                    }
                    println!(" {unit}");
                }
                Err(e) => println!("{name}: {what}: read failed ({e})"),
            }
        }
    }

    println!("{count} sensors");
    println!("Sample done");
}
