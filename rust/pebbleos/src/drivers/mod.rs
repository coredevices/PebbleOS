// SPDX-FileCopyrightText: 2026 Core Devices LLC
// SPDX-License-Identifier: Apache-2.0

//! Device classes.
//!
//! A device is a handle, free to copy and share between threads: its class
//! does the locking. What a caller has to give back is a guard, which does so
//! when dropped.
//!
//! A class needs its Kconfig symbol, and a role of the board a device, or an
//! application that uses them does not link.

/// Defines the handle of a device class.
macro_rules! device {
    ($(#[$meta:meta])* $name:ident($raw:ident)) => {
        $(#[$meta])*
        #[derive(Clone, Copy)]
        pub struct $name(*const $crate::sys::$raw);

        // SAFETY: devices are constant, and the calls of each class may run in
        // several threads at once: the class takes the device lock where a call
        // needs one, as the device model asks.
        unsafe impl Send for $name {}
        unsafe impl Sync for $name {}
    };
}

pub mod als;
pub mod backlight;
pub mod charger;
pub mod flash;
pub mod haptics;
pub mod led;
pub mod rng;
pub mod rtc;
pub mod sensor;
