// SPDX-FileCopyrightText: 2026 Core Devices LLC
// SPDX-License-Identifier: Apache-2.0

//! LEDs, with `CONFIG_LED`.

use crate::errno::{Errno, Result};
use crate::sys;

/// Full brightness.
pub const BRIGHTNESS_MAX: u8 = sys::PBL_LED_BRIGHTNESS_MAX as u8;

device! {
    /// An LED, of one color or several.
    ///
    /// Its calls take the device lock, so they are not for interrupts.
    Led(pbl_led)
}

impl Led {
    /// The board's status LED, its `status_led` role.
    pub fn status() -> Led {
        // SAFETY: a constant the build defines, which points to a device.
        Led(unsafe { sys::STATUS_LED })
    }

    /// Sets the brightness, 0 being off, and the color, as 0xRRGGBB, which an
    /// LED of a single color ignores.
    ///
    /// Fails with [`Errno::ENODEV`] if the LED is not ready.
    pub fn set(self, brightness: u8, rgb: u32) -> Result<()> {
        // SAFETY: the device is valid.
        Errno::result(unsafe { sys::pbl_led_set(self.0, brightness, rgb) })
    }

    /// As [`Led::set`], for a controller that may have lost its
    /// configuration.
    pub fn refresh(self, brightness: u8, rgb: u32) -> Result<()> {
        // SAFETY: the device is valid.
        Errno::result(unsafe { sys::pbl_led_refresh(self.0, brightness, rgb) })
    }
}
