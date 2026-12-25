// SPDX-FileCopyrightText: 2026 Core Devices LLC
// SPDX-License-Identifier: Apache-2.0

//! Real-time clocks, with `CONFIG_RTC`.
//!
//! They keep the wall clock through resets. [`time::realtime`] is the
//! running one.
//!
//! [`time::realtime`]: crate::time::realtime

use core::ffi::c_void;
use core::ops::{Deref, RangeInclusive};
use core::ptr;

use crate::errno::{Errno, Result};
use crate::sys;

device! {
    /// A real-time clock. Times are UTC seconds since the epoch.
    ///
    /// Its calls but [`Rtc::range`] take the device lock, so they are not for
    /// interrupts, an alarm's function included.
    Rtc(pbl_rtc)
}

impl Rtc {
    /// The board's clock, its `rtc` role.
    pub fn board() -> Rtc {
        // SAFETY: a constant the build defines, which points to a device.
        Rtc(unsafe { sys::RTC })
    }

    /// Reads the time.
    ///
    /// Fails with [`Errno::ENODEV`] if the clock is not ready.
    pub fn time(self) -> Result<i64> {
        let mut t: sys::time_t = 0;
        // SAFETY: the device is valid, and the time is written during the call.
        Errno::result(unsafe { sys::pbl_rtc_get_time(self.0, &mut t) })?;
        Ok(t as i64)
    }

    /// Sets the time.
    ///
    /// Fails with [`Errno::EINVAL`] if it is out of [`Rtc::range`], or
    /// [`Errno::ENODEV`] if the clock is not ready.
    pub fn set_time(self, t: i64) -> Result<()> {
        // SAFETY: the device is valid.
        Errno::result(unsafe { sys::pbl_rtc_set_time(self.0, time_t(t)?) })
    }

    /// The times the clock can hold.
    pub fn range(self) -> RangeInclusive<i64> {
        let (mut min, mut max): (sys::time_t, sys::time_t) = (0, 0);
        // SAFETY: the device is valid, and the times are written during the call.
        unsafe { sys::pbl_rtc_get_range(self.0, &mut min, &mut max) };
        min as i64..=max as i64
    }

    /// Arms `alarm` for the time `t`, replacing the one that is armed. It
    /// fires once, and wakes the system if it is powered off by then.
    ///
    /// Fails with [`Errno::ENOTSUP`] if the clock has no alarm,
    /// [`Errno::EINVAL`] if `t` is not after the current time,
    /// [`Errno::ERANGE`] if it is too far, or [`Errno::ENODEV`] if the clock is
    /// not ready.
    pub fn set_alarm<T: Sync>(self, t: i64, alarm: &'static Alarm<T>) -> Result<()> {
        // SAFETY: the device is valid, and the alarm is static and of the type
        // its callback takes. The class sets the callback and its data under
        // the device lock, so the callback is only ever given its own alarm.
        Errno::result(unsafe {
            sys::pbl_rtc_set_alarm(
                self.0,
                time_t(t)?,
                Some(fired::<T>),
                ptr::from_ref(alarm).cast_mut().cast(),
            )
        })
    }

    /// Arms the alarm only to wake the system, see [`Rtc::set_alarm`].
    pub fn set_wakeup(self, t: i64) -> Result<()> {
        // SAFETY: the device is valid, and there is no callback.
        Errno::result(unsafe { sys::pbl_rtc_set_alarm(self.0, time_t(t)?, None, ptr::null_mut()) })
    }

    /// Disarms the alarm. Its function may be running.
    ///
    /// Fails with [`Errno::ENOTSUP`] if the clock has no alarm, or
    /// [`Errno::ENODEV`] if it is not ready.
    pub fn cancel_alarm(self) -> Result<()> {
        // SAFETY: the device is valid.
        Errno::result(unsafe { sys::pbl_rtc_cancel_alarm(self.0) })
    }
}

// Some C libraries have a time_t narrower than 64 bits.
#[allow(clippy::useless_conversion)]
fn time_t(t: i64) -> Result<sys::time_t> {
    t.try_into().map_err(|_| Errno::EINVAL)
}

/// What an alarm calls, from the interrupt of the clock: a function, which
/// must be short, never block nor call the clock, with data of type `T` it
/// gets through the alarm.
pub struct Alarm<T: Sync + 'static = ()> {
    handler: fn(&'static Alarm<T>),
    data: T,
}

impl<T: Sync> Alarm<T> {
    /// An alarm that calls `handler`, with `data`.
    pub const fn new(handler: fn(&'static Alarm<T>), data: T) -> Alarm<T> {
        Alarm { handler, data }
    }
}

impl<T: Sync> Deref for Alarm<T> {
    type Target = T;

    fn deref(&self) -> &T {
        &self.data
    }
}

unsafe extern "C" fn fired<T: Sync + 'static>(_rtc: *const sys::pbl_rtc, alarm: *mut c_void) {
    // SAFETY: set_alarm() gives a static Alarm<T>, only ever shared.
    let alarm = unsafe { &*(alarm as *const Alarm<T>) };
    (alarm.handler)(alarm);
}
