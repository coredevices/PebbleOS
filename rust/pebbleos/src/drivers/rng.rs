// SPDX-FileCopyrightText: 2026 Core Devices LLC
// SPDX-License-Identifier: Apache-2.0

//! Random number generators, with `CONFIG_RNG`.

use crate::errno::{Errno, Result};
use crate::sys;

device! {
    /// A hardware random number generator.
    Rng(pbl_rng)
}

impl Rng {
    /// The board's generator, its `rng` role.
    pub fn board() -> Rng {
        // SAFETY: a constant the build defines, which points to a device.
        Rng(unsafe { sys::RNG })
    }

    /// Fills `buf` with random bytes. On an error, do not use any of it.
    ///
    /// Fails with [`Errno::ENODEV`] if the generator is not ready.
    pub fn fill(self, buf: &mut [u8]) -> Result<()> {
        // SAFETY: the device is valid, and the buffer is written during the call.
        Errno::result(unsafe { sys::pbl_rng_read(self.0, buf.as_mut_ptr().cast(), buf.len() as _) })
    }

    /// A random word, see [`Rng::fill`].
    pub fn next_u32(self) -> Result<u32> {
        let mut word = [0; 4];
        self.fill(&mut word)?;
        Ok(u32::from_ne_bytes(word))
    }
}
