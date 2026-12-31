// SPDX-FileCopyrightText: 2026 Core Devices LLC
// SPDX-License-Identifier: Apache-2.0

//! Ambient light sensors, with `CONFIG_ALS`.

use crate::errno::{Errno, Result};
use crate::sys;

/// Upper bound of the raw light levels.
pub const LEVEL_MAX: u32 = sys::PBL_ALS_LEVEL_MAX;

device! {
    /// An ambient light sensor.
    ///
    /// Its calls take the device lock, so they are not for interrupts.
    Als(pbl_als)
}

impl Als {
    /// The board's sensor, its `als` role.
    pub fn board() -> Als {
        // SAFETY: a constant the build defines, which points to a device.
        Als(unsafe { sys::ALS })
    }

    /// Whether the sensor came up.
    pub fn is_ready(self) -> bool {
        // SAFETY: the device is valid.
        unsafe { sys::pbl_als_is_ready(self.0) }
    }

    /// Reads the light level, in raw counts up to [`LEVEL_MAX`].
    ///
    /// Fails with [`Errno::ENODEV`] if the sensor is not ready.
    pub fn read(self) -> Result<u32> {
        let mut level = 0;
        // SAFETY: the device is valid, and the level is written during the call.
        Errno::result(unsafe { sys::pbl_als_read(self.0, &mut level) })?;
        Ok(level)
    }

    /// Announces that readings will be wanted soon, until the guard is
    /// dropped, so sensors that sample continuously can start.
    ///
    /// Fails with [`Errno::ENODEV`] if the sensor is not ready.
    pub fn prime(self) -> Result<Primed> {
        self.ready()?;
        // SAFETY: the device is valid; the guard balances the call.
        unsafe { sys::pbl_als_prime(self.0) };
        Ok(Primed(self))
    }

    /// Stops sampling until the guard is dropped, while something disturbs
    /// the sensor, as the backlight does.
    ///
    /// Fails with [`Errno::ENODEV`] if the sensor is not ready.
    pub fn suspend(self) -> Result<Suspended> {
        self.ready()?;
        // SAFETY: the device is valid; the guard balances the call.
        unsafe { sys::pbl_als_suspend(self.0) };
        Ok(Suspended(self))
    }

    /// Whether the sensor is calibrated to lux.
    pub fn has_lux(self) -> bool {
        // SAFETY: the device is valid.
        unsafe { sys::pbl_als_has_lux(self.0) }
    }

    /// Converts a level to lux; uncalibrated sensors return it unchanged.
    pub fn to_lux(self, level: u32) -> u32 {
        // SAFETY: the device is valid.
        unsafe { sys::pbl_als_to_lux(self.0, level) }
    }

    // The class ignores references to a sensor that is not ready, so there is
    // none for a guard to drop.
    fn ready(self) -> Result<()> {
        if self.is_ready() {
            Ok(())
        } else {
            Err(Errno::ENODEV)
        }
    }
}

/// Keeps a sensor primed, see [`Als::prime`].
#[must_use = "the sensor is released when this is dropped"]
pub struct Primed(Als);

impl Drop for Primed {
    fn drop(&mut self) {
        // SAFETY: balances the call that made the guard.
        unsafe { sys::pbl_als_release(self.0.0) }
    }
}

/// Keeps a sensor suspended, see [`Als::suspend`].
#[must_use = "the sensor resumes when this is dropped"]
pub struct Suspended(Als);

impl Drop for Suspended {
    fn drop(&mut self) {
        // SAFETY: balances the call that made the guard.
        unsafe { sys::pbl_als_resume(self.0.0) }
    }
}
