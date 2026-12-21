// SPDX-FileCopyrightText: 2026 Core Devices LLC
// SPDX-License-Identifier: Apache-2.0

//! Battery chargers, with `CONFIG_CHARGER`.

use core::cell::UnsafeCell;
use core::ops::Deref;
use core::ptr;
use core::sync::atomic::{AtomicPtr, Ordering};

use crate::errno::{Errno, Result};
use crate::sys;

/// Charge status.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Status {
    /// Not charging, or not reported.
    Unknown,
    /// Battery full.
    Full,
    /// Trickle charging.
    Trickle,
    /// Constant current charging.
    ConstantCurrent,
    /// Constant voltage charging.
    ConstantVoltage,
}

/// Battery measurements.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Measurements {
    /// Voltage in mV.
    pub voltage_mv: i32,
    /// Current in uA, positive while discharging.
    pub current_ua: i32,
    /// Temperature in millidegrees Celsius.
    pub temp_mc: i32,
}

device! {
    /// A battery charger.
    ///
    /// Its calls take the device lock, so they are not for interrupts, and
    /// panic if the charger is not ready.
    Charger(pbl_charger)
}

impl Charger {
    /// The board's charger, its `charger` role.
    pub fn board() -> Charger {
        // SAFETY: a constant the build defines, which points to a device.
        Charger(unsafe { sys::CHARGER })
    }

    /// Whether external power is present.
    pub fn is_online(self) -> Result<bool> {
        let mut online = false;
        // SAFETY: the device is valid, and the state is written during the call.
        Errno::result(unsafe { sys::pbl_charger_is_online(self.0, &mut online) })?;
        Ok(online)
    }

    /// The charge status.
    pub fn status(self) -> Result<Status> {
        use sys::pbl_charger_status::*;

        let mut status = PBL_CHARGER_STATUS_UNKNOWN;
        // SAFETY: the device is valid, and the status is written during the call.
        Errno::result(unsafe { sys::pbl_charger_get_status(self.0, &mut status) })?;
        Ok(match status {
            PBL_CHARGER_STATUS_FULL => Status::Full,
            PBL_CHARGER_STATUS_TRICKLE => Status::Trickle,
            PBL_CHARGER_STATUS_CONSTANT_CURRENT => Status::ConstantCurrent,
            PBL_CHARGER_STATUS_CONSTANT_VOLTAGE => Status::ConstantVoltage,
            _ => Status::Unknown,
        })
    }

    /// Measures the battery.
    ///
    /// Fails with [`Errno::ENOTSUP`] if the charger measures nothing.
    pub fn measurements(self) -> Result<Measurements> {
        let mut meas = sys::pbl_charger_measurements {
            voltage_mv: 0,
            current_ua: 0,
            temp_mc: 0,
        };
        // SAFETY: the device is valid, and they are written during the call.
        Errno::result(unsafe { sys::pbl_charger_get_measurements(self.0, &mut meas) })?;
        Ok(Measurements {
            voltage_mv: meas.voltage_mv,
            current_ua: meas.current_ua,
            temp_mc: meas.temp_mc,
        })
    }

    /// Allows charging or not.
    ///
    /// Fails with [`Errno::ENOTSUP`] if the charger decides by itself.
    pub fn enable(self, enable: bool) -> Result<()> {
        // SAFETY: the device is valid.
        Errno::result(unsafe { sys::pbl_charger_enable(self.0, enable) })
    }

    /// Lets the battery supply a high current, as the speaker needs, until
    /// the guard is dropped.
    ///
    /// Fails with [`Errno::ENOTSUP`] if the charger has no such limit.
    pub fn high_load(self) -> Result<HighLoad> {
        // SAFETY: the device is valid; the guard balances the call.
        Errno::result(unsafe { sys::pbl_charger_high_load_request(self.0) })?;
        Ok(HighLoad(self))
    }

    /// Has `listener` called when external power comes or goes, until
    /// [`Listener::remove`].
    ///
    /// Fails with [`Errno::EBUSY`] if it is added already, to any charger.
    pub fn add_listener<T: Sync>(self, listener: &'static Listener<T>) -> Result<()> {
        listener
            .charger
            .compare_exchange(
                ptr::null_mut(),
                CHANGING,
                Ordering::Acquire,
                Ordering::Relaxed,
            )
            .map_err(|_| Errno::EBUSY)?;
        // SAFETY: the device is valid, and the listener is static and in no
        // list, which only this call changes for now.
        unsafe { sys::pbl_charger_add_listener(self.0, listener.raw.get()) };
        listener.charger.store(self.0.cast_mut(), Ordering::Release);
        Ok(())
    }
}

/// Holds a request for a high current, see [`Charger::high_load`].
#[must_use = "the request is released when this is dropped"]
pub struct HighLoad(Charger);

impl Drop for HighLoad {
    fn drop(&mut self) {
        // The request is released even if the limit cannot be applied.
        // SAFETY: balances the call that made the guard.
        let _ = unsafe { sys::pbl_charger_high_load_release(self.0.0) };
    }
}

// The charger of a listener being added or removed: no device is there.
const CHANGING: *mut sys::pbl_charger = ptr::dangling_mut();

/// A function called when external power comes or goes, from a thread, with
/// data of type `T` it gets through the listener.
#[repr(C)]
pub struct Listener<T: Sync + 'static = ()> {
    raw: UnsafeCell<sys::pbl_charger_listener>,
    // Null unless added: the list of a charger holds a listener once.
    charger: AtomicPtr<sys::pbl_charger>,
    handler: fn(&'static Listener<T>, Charger),
    data: T,
}

// SAFETY: the class serializes access to the list, and the data is Sync.
unsafe impl<T: Sync> Sync for Listener<T> {}

impl<T: Sync> Listener<T> {
    /// A listener that calls `handler`, with `data`.
    pub const fn new(handler: fn(&'static Listener<T>, Charger), data: T) -> Listener<T> {
        Listener {
            raw: UnsafeCell::new(sys::pbl_charger_listener {
                online_changed: Some(online_changed::<T>),
                next: ptr::null_mut(),
            }),
            charger: AtomicPtr::new(ptr::null_mut()),
            handler,
            data,
        }
    }

    /// Removes it from its charger, once its function is done if it is
    /// running in another thread; false if it was not added.
    pub fn remove(&'static self) -> bool {
        let charger = self.charger.load(Ordering::Relaxed);
        if charger.is_null()
            || charger == CHANGING
            || self
                .charger
                .compare_exchange(charger, CHANGING, Ordering::Acquire, Ordering::Relaxed)
                .is_err()
        {
            return false;
        }
        // SAFETY: the listener is in the list of this charger, which only this
        // call changes for now.
        unsafe { sys::pbl_charger_remove_listener(charger, self.raw.get()) };
        self.charger.store(ptr::null_mut(), Ordering::Release);
        true
    }
}

impl<T: Sync> Deref for Listener<T> {
    type Target = T;

    fn deref(&self) -> &T {
        &self.data
    }
}

unsafe extern "C" fn online_changed<T: Sync + 'static>(
    charger: *const sys::pbl_charger,
    raw: *mut sys::pbl_charger_listener,
) {
    // SAFETY: the class's listener is the first field of a static Listener<T>.
    let listener = unsafe { &*(raw as *const Listener<T>) };
    (listener.handler)(listener, Charger(charger));
}
