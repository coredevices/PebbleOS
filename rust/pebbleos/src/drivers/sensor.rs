// SPDX-FileCopyrightText: 2026 Core Devices LLC
// SPDX-License-Identifier: Apache-2.0

//! Sensors, with `CONFIG_SENSOR`: the latest values of their channels.

use core::ffi::CStr;
use core::ptr;

use crate::errno::{Errno, Result};
use crate::sys;

/// What a channel measures, and the SI unit it comes in.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Type {
    /// Acceleration, in m/s², a vector.
    Accel,
    /// Angular velocity, in rad/s, a vector.
    AnglVel,
    /// Magnetic field, in T, a vector.
    Magn,
    /// Temperature, in °C.
    Temp,
    /// Pressure, in Pa.
    Pressure,
    /// Light on a photodiode, as its photocurrent, in A.
    Intensity,
    /// Light measured to detect what is in front of the sensor, in A.
    Proximity,
}

impl Type {
    /// All of them.
    pub const ALL: [Type; 7] = [
        Type::Accel,
        Type::AnglVel,
        Type::Magn,
        Type::Temp,
        Type::Pressure,
        Type::Intensity,
        Type::Proximity,
    ];

    fn raw(self) -> sys::pbl_sensor_type::Type {
        use sys::pbl_sensor_type::*;

        match self {
            Self::Accel => PBL_SENSOR_ACCEL,
            Self::AnglVel => PBL_SENSOR_ANGL_VEL,
            Self::Magn => PBL_SENSOR_MAGN,
            Self::Temp => PBL_SENSOR_TEMP,
            Self::Pressure => PBL_SENSOR_PRESSURE,
            Self::Intensity => PBL_SENSOR_INTENSITY,
            Self::Proximity => PBL_SENSOR_PROXIMITY,
        }
    }
}

/// What a channel measures of its type.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Modifier {
    /// The whole vector, or the plain channel of a type that is not one.
    None,
    /// X axis, toward the right of the device.
    X,
    /// Y axis, toward the top of the device.
    Y,
    /// Z axis, out of the display.
    Z,
    /// Ambient temperature, next to that of an object.
    TempAmbient,
    /// Temperature of an object.
    TempObject,
    /// Light of a green LED.
    LightGreen,
    /// Light of a red LED.
    LightRed,
    /// Light of an infrared LED.
    LightIr,
}

impl Modifier {
    fn raw(self) -> sys::pbl_sensor_mod::Type {
        use sys::pbl_sensor_mod::*;

        match self {
            Self::None => PBL_SENSOR_MOD_NONE,
            Self::X => PBL_SENSOR_MOD_X,
            Self::Y => PBL_SENSOR_MOD_Y,
            Self::Z => PBL_SENSOR_MOD_Z,
            Self::TempAmbient => PBL_SENSOR_MOD_TEMP_AMBIENT,
            Self::TempObject => PBL_SENSOR_MOD_TEMP_OBJECT,
            Self::LightGreen => PBL_SENSOR_MOD_LIGHT_GREEN,
            Self::LightRed => PBL_SENSOR_MOD_LIGHT_RED,
            Self::LightIr => PBL_SENSOR_MOD_LIGHT_IR,
        }
    }
}

/// A channel of a sensor. A [`Type`] is the one without modifier.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Channel {
    /// Type.
    pub ty: Type,
    /// Modifier.
    pub modifier: Modifier,
    /// Index among the channels of the same type and modifier, usually 0.
    pub index: u8,
}

impl From<Type> for Channel {
    fn from(ty: Type) -> Channel {
        Channel {
            ty,
            modifier: Modifier::None,
            index: 0,
        }
    }
}

/// The values of a channel at a time.
#[derive(Clone, Copy, Debug)]
pub struct Reading {
    values: [i32; 3],
    len: usize,
    saturated: bool,
}

impl Reading {
    /// The values: X, Y and Z in the device frame for a whole vector, one
    /// otherwise.
    pub fn values(&self) -> &[i32] {
        &self.values[..self.len]
    }

    /// Whether a value did not fit in 32 bits, and is the closest that does.
    pub fn saturated(&self) -> bool {
        self.saturated
    }
}

device! {
    /// A sensor.
    ///
    /// Its calls take the device lock, so they are not for interrupts.
    Sensor(pbl_sensor)
}

macro_rules! roles {
    ($($(#[$meta:meta])* $name:ident = $role:ident;)*) => {
        impl Sensor {
            $(
                $(#[$meta])*
                pub fn $name() -> Sensor {
                    // SAFETY: a constant the build defines, which points to a
                    // device.
                    Sensor(unsafe { sys::$role })
                }
            )*
        }
    };
}

roles! {
    /// The board's accelerometer, its `accel` role, with
    /// `CONFIG_SENSOR_ACCEL`.
    accel = ACCEL;
    /// The board's gyroscope, its `gyro` role, with
    /// `CONFIG_SENSOR_GYRO`.
    gyro = GYRO;
    /// The board's magnetometer, its `mag` role, with
    /// `CONFIG_SENSOR_MAG`.
    mag = MAG;
    /// The board's die temperature sensor, its `die_temp` role, with
    /// `CONFIG_SENSOR_TEMP`.
    die_temp = DIE_TEMP;
    /// The board's barometer, its `pressure` role, with
    /// `CONFIG_SENSOR_PRESSURE`.
    pressure = PRESSURE;
    /// The board's optical front end, its `ppg` role, with
    /// `CONFIG_SENSOR_PPG`.
    ppg = PPG;
}

impl Sensor {
    /// Every sensor of the board, with a role or not.
    pub fn all() -> impl Iterator<Item = Sensor> {
        let next = |prev| {
            // SAFETY: null or a sensor, as the call takes.
            let sensor = unsafe { sys::pbl_sensor_next(prev) };
            (!sensor.is_null()).then_some(Sensor(sensor))
        };
        core::iter::successors(next(ptr::null()), move |s| next(s.0))
    }

    /// The name of the sensor, `?` without `CONFIG_DEVICE_NAMES`.
    pub fn name(self) -> &'static str {
        // SAFETY: the device is valid, and its name is a constant string.
        let name = unsafe { CStr::from_ptr(sys::pbl_sensor_get_name(self.0)) };
        name.to_str().unwrap_or("?")
    }

    /// Whether the sensor came up.
    pub fn is_ready(self) -> bool {
        // SAFETY: the device is valid.
        unsafe { sys::pbl_sensor_is_ready(self.0) }
    }

    /// Whether the sensor measures a type.
    pub fn has_type(self, ty: Type) -> bool {
        // SAFETY: the device is valid.
        unsafe { sys::pbl_sensor_has_type(self.0, ty.raw()) }
    }

    /// Reads the latest values of a channel, in the SI unit of its type times
    /// `scale`, a power of ten up to 10^9: 1000 gives mm/s² or m°C.
    ///
    /// May block for a conversion. Fails with [`Errno::ENOTSUP`] if the
    /// sensor does not have the channel, [`Errno::EINVAL`] if `scale` is not
    /// valid, or [`Errno::ENODEV`] if the sensor is not ready.
    pub fn read(self, channel: impl Into<Channel>, scale: u32) -> Result<Reading> {
        let channel = channel.into();
        let spec = sys::pbl_sensor_chan_spec {
            type_: channel.ty.raw() as u8,
            mod_: channel.modifier.raw() as u8,
            idx: channel.index,
        };
        let mut values = [0; 3];
        // SAFETY: the device is valid, and channels have 3 values at most,
        // which are written during the call.
        let result = Errno::result(unsafe {
            sys::pbl_sensor_read(self.0, spec, scale, values.as_mut_ptr(), ptr::null_mut())
        });
        let saturated = result == Err(Errno::ERANGE);
        if !saturated {
            result?;
        }
        Ok(Reading {
            values,
            // SAFETY: a pure function.
            len: unsafe { sys::pbl_sensor_num_values(spec) }.into(),
            saturated,
        })
    }
}
