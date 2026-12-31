// SPDX-FileCopyrightText: 2026 Core Devices LLC
// SPDX-License-Identifier: Apache-2.0

//! Backlights, with `CONFIG_BACKLIGHT`.

use crate::errno::{Errno, Result};
use crate::sys;

/// Full brightness.
pub const BRIGHTNESS_MAX: u8 = sys::PBL_BACKLIGHT_BRIGHTNESS_MAX as u8;

device! {
    /// A backlight.
    ///
    /// Its calls take the device lock, so they are not for interrupts.
    Backlight(pbl_backlight)
}

impl Backlight {
    /// The board's backlight, its `backlight` role.
    pub fn board() -> Backlight {
        // SAFETY: a constant the build defines, which points to a device.
        Backlight(unsafe { sys::BACKLIGHT })
    }

    /// Sets the brightness, from 0, off, to [`BRIGHTNESS_MAX`], which larger
    /// values are clamped to.
    ///
    /// Fails with [`Errno::ENODEV`] if the backlight is not ready.
    pub fn set_brightness(self, brightness: u8) -> Result<()> {
        // SAFETY: the device is valid.
        Errno::result(unsafe { sys::pbl_backlight_set_brightness(self.0, brightness) })
    }

    /// The level of the hardware for a brightness: two with the same level
    /// look the same.
    pub fn level(self, brightness: u8) -> u8 {
        // SAFETY: the device is valid.
        unsafe { sys::pbl_backlight_get_level(self.0, brightness) }
    }

    /// Applies the brightness and color to the hardware again.
    ///
    /// Fails with [`Errno::ENODEV`] if the backlight is not ready.
    pub fn refresh(self) -> Result<()> {
        // SAFETY: the device is valid.
        Errno::result(unsafe { sys::pbl_backlight_refresh(self.0) })
    }

    /// Sets the color, as 0xRRGGBB.
    ///
    /// Fails with [`Errno::ENOTSUP`] if the backlight has none, or
    /// [`Errno::ENODEV`] if it is not ready.
    pub fn set_color(self, rgb: u32) -> Result<()> {
        // SAFETY: the device is valid.
        Errno::result(unsafe { sys::pbl_backlight_set_color(self.0, rgb) })
    }

    /// The color, as 0xRRGGBB.
    pub fn color(self) -> u32 {
        // SAFETY: the device is valid.
        unsafe { sys::pbl_backlight_get_color(self.0) }
    }
}
