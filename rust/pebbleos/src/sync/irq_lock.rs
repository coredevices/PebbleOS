// SPDX-FileCopyrightText: 2026 Core Devices LLC
// SPDX-License-Identifier: Apache-2.0

use core::cell::{Cell, UnsafeCell};

use crate::irq;

/// Data shared with interrupts, reached with interrupts locked.
///
/// For what a [`Mutex`](super::Mutex) cannot protect, as interrupts cannot
/// wait for one. Interrupts are held up meanwhile: keep it short, and never
/// block.
pub struct IrqLock<T: ?Sized> {
    held: Cell<bool>,
    data: UnsafeCell<T>,
}

// SAFETY: locking interrupts keeps other contexts out, and `held` refuses the
// one that has the data already. `held` is only used with interrupts locked.
unsafe impl<T: ?Sized + Send> Send for IrqLock<T> {}
unsafe impl<T: ?Sized + Send> Sync for IrqLock<T> {}

impl<T> IrqLock<T> {
    /// A lock holding `data`.
    pub const fn new(data: T) -> IrqLock<T> {
        IrqLock {
            held: Cell::new(false),
            data: UnsafeCell::new(data),
        }
    }
}

impl<T: ?Sized> IrqLock<T> {
    /// Runs `f` on the data with interrupts locked, from a thread or an
    /// interrupt.
    ///
    /// # Panics
    ///
    /// If `f` uses the same lock, as it would get the data twice.
    pub fn with<R>(&self, f: impl FnOnce(&mut T) -> R) -> R {
        irq::locked(|| {
            assert!(!self.held.replace(true), "interrupt lock already held");
            // SAFETY: interrupts are locked, and nothing else has the data.
            let r = f(unsafe { &mut *self.data.get() });
            self.held.set(false);
            r
        })
    }

    /// The data, which `&mut` keeps anything else from using.
    pub fn get_mut(&mut self) -> &mut T {
        self.data.get_mut()
    }
}
