// SPDX-FileCopyrightText: 2026 Core Devices LLC
// SPDX-License-Identifier: Apache-2.0

#![no_std]

use core::time::Duration;

use pebbleos::sync::{IrqLock, Semaphore};
use pebbleos::thread;
use pebbleos::time::Instant;
use pebbleos::timer::Timer;
use pebbleos::{Result, println};

const BLINKS: u32 = 5;
const BLINK_PERIOD: Duration = Duration::from_millis(20);

// What the timer acts on, which its function gets through it.
struct Blinker {
    done: Semaphore,
    blinks: IrqLock<Blinks>,
}

// What the interrupt and main() share.
struct Blinks {
    count: u32,
    last_ms: u32,
}

static BLINKER: Timer<Blinker> = Timer::new(
    blink,
    Blinker {
        done: Semaphore::new(0, 1),
        blinks: IrqLock::new(Blinks {
            count: 0,
            last_ms: 0,
        }),
    },
);

// Runs in the tick interrupt: keep it short, and never block.
fn blink(timer: &'static Timer<Blinker>) {
    let count = timer.blinks.with(|blinks| {
        blinks.count += 1;
        blinks.last_ms = Instant::now().as_millis() as u32;
        blinks.count
    });

    // Timers are one-shot: one that repeats starts itself again.
    if count < BLINKS {
        timer.start(BLINK_PERIOD);
    } else {
        timer.done.give();
    }
}

#[pebbleos::main]
fn main() -> Result<()> {
    let start_ms = Instant::now().as_millis() as u32;

    BLINKER.start(BLINK_PERIOD);
    BLINKER.done.take(Duration::from_secs(1))?;

    let (count, last_ms) = BLINKER.blinks.with(|b| (b.count, b.last_ms));
    let elapsed = last_ms - start_ms;
    println!(
        "main: {} blinks, the last one {} {} ms after the start",
        count,
        if elapsed >= BLINKS * 20 {
            "at least"
        } else {
            "less than"
        },
        BLINKS * 20
    );

    BLINKER.blinks.with(|b| b.count = 0);
    BLINKER.start(Duration::from_secs(10));
    thread::sleep(Duration::from_millis(10));
    println!(
        "main: started for 10 s, active: {}, more than 5 s left: {}",
        yes_no(BLINKER.is_active()),
        yes_no(BLINKER.remaining() > Duration::from_secs(5))
    );

    BLINKER.stop();
    println!("main: stopped, active: {}", yes_no(BLINKER.is_active()));
    thread::sleep(Duration::from_millis(20));
    println!(
        "main: stopped before it expired, {} blinks since",
        BLINKER.blinks.with(|b| b.count)
    );

    println!("Sample done");

    Ok(())
}

fn yes_no(b: bool) -> &'static str {
    if b { "yes" } else { "no" }
}
