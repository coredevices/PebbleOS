// SPDX-FileCopyrightText: 2026 Core Devices LLC
// SPDX-License-Identifier: Apache-2.0

//! Haptic actuators, with `CONFIG_HAPTICS`.

use core::time::Duration;

use crate::errno::{Errno, Result};
use crate::sys;

/// Full amplitude.
pub const AMPLITUDE_MAX: u8 = sys::PBL_HAPTICS_AMPLITUDE_MAX as u8;

/// A short effect, from the lightest to the heaviest.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Primitive {
    /// Lightest effect the actuator renders.
    Tick,
    /// Sharp tap.
    Click,
    /// Heavy tap.
    Thud,
}

impl Primitive {
    /// All of them.
    pub const ALL: [Primitive; 3] = [Primitive::Tick, Primitive::Click, Primitive::Thud];

    fn raw(self) -> sys::pbl_haptics_primitive::Type {
        match self {
            Primitive::Tick => sys::pbl_haptics_primitive::PBL_HAPTICS_PRIMITIVE_TICK,
            Primitive::Click => sys::pbl_haptics_primitive::PBL_HAPTICS_PRIMITIVE_CLICK,
            Primitive::Thud => sys::pbl_haptics_primitive::PBL_HAPTICS_PRIMITIVE_THUD,
        }
    }
}

device! {
    /// A haptic actuator.
    ///
    /// The last call wins, whoever makes it. Its calls take the device lock,
    /// so they are not for interrupts.
    Haptics(pbl_haptics)
}

impl Haptics {
    /// The board's actuator, its `haptics` role.
    pub fn board() -> Haptics {
        // SAFETY: a constant the build defines, which points to a device.
        Haptics(unsafe { sys::HAPTICS })
    }

    /// Whether the actuator has a primitive.
    pub fn has(self, primitive: Primitive) -> bool {
        // SAFETY: the device is valid, and its properties are constant.
        let props = unsafe { &*sys::pbl_haptics_get_props(self.0) };
        props.primitives & (1 << primitive.raw()) != 0
    }

    /// Vibrates until [`Haptics::off`], at an amplitude up to
    /// [`AMPLITUDE_MAX`]; 0 turns it off.
    ///
    /// Fails with [`Errno::EINVAL`] if the amplitude is out of range, or
    /// [`Errno::ENODEV`] if the actuator is not ready.
    pub fn on(self, amplitude: u8) -> Result<()> {
        // SAFETY: the device is valid.
        Errno::result(unsafe { sys::pbl_haptics_on(self.0, amplitude) })
    }

    /// Stops vibrating, and any primitive that plays.
    ///
    /// Fails with [`Errno::ENODEV`] if the actuator is not ready.
    pub fn off(self) -> Result<()> {
        // SAFETY: the device is valid.
        Errno::result(unsafe { sys::pbl_haptics_off(self.0) })
    }

    /// Starts a primitive at an amplitude from 1 to [`AMPLITUDE_MAX`], and
    /// returns the time it takes. It ends by itself.
    ///
    /// Fails with [`Errno::ENOTSUP`] if the actuator does not have it,
    /// [`Errno::EINVAL`] if the amplitude is out of range, or
    /// [`Errno::ENODEV`] if the actuator is not ready.
    pub fn play(self, primitive: Primitive, amplitude: u8) -> Result<Duration> {
        let mut ms = 0;
        // SAFETY: the device is valid, and the time is written during the call.
        Errno::result(unsafe {
            sys::pbl_haptics_play(self.0, primitive.raw(), amplitude, &mut ms)
        })?;
        Ok(Duration::from_millis(ms.into()))
    }
}
