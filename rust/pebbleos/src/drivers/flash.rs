// SPDX-FileCopyrightText: 2026 Core Devices LLC
// SPDX-License-Identifier: Apache-2.0

//! Flash memories, with `CONFIG_FLASH`.

use crate::errno::{Errno, Result};
use crate::sys;

/// How a flash is organized, in bytes.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Geometry {
    /// Size.
    pub size: u32,
    /// Program page.
    pub page_size: u32,
    /// Unit the flash programs at once, 0 for single bytes.
    pub write_size: u32,
    /// Large erase unit.
    pub sector_size: u32,
    /// Small erase unit.
    pub subsector_size: u32,
}

device! {
    /// A flash. Addresses are offsets from its first byte.
    ///
    /// Its calls take the device lock, so they are not for interrupts.
    Flash(pbl_flash)
}

impl Flash {
    /// The board's storage flash, its `flash` role.
    pub fn board() -> Flash {
        // SAFETY: a constant the build defines, which points to a device.
        Flash(unsafe { sys::FLASH })
    }

    /// How the flash is organized.
    pub fn geometry(self) -> Geometry {
        // SAFETY: the device is valid, and its geometry is constant.
        let geometry = unsafe { &*sys::pbl_flash_get_geometry(self.0) };
        Geometry {
            size: geometry.size,
            page_size: geometry.page_size,
            write_size: geometry.write_size,
            sector_size: geometry.sector_size,
            subsector_size: geometry.subsector_size,
        }
    }

    /// Whether data is only written over erased flash.
    pub fn needs_erase(self) -> bool {
        // SAFETY: the device is valid.
        unsafe { sys::pbl_flash_needs_erase(self.0) }
    }

    /// Reads into `buf`.
    ///
    /// Fails with [`Errno::EINVAL`] if the range is outside the flash, or
    /// [`Errno::ENODEV`] if the flash is not ready.
    pub fn read(self, addr: u32, buf: &mut [u8]) -> Result<()> {
        // SAFETY: the device is valid, and the buffer is written during the call.
        Errno::result(unsafe {
            sys::pbl_flash_read(self.0, addr, buf.as_mut_ptr().cast(), buf.len() as _)
        })
    }

    /// Programs `data`, into an erased range if the flash
    /// [needs it](Flash::needs_erase).
    ///
    /// Fails with [`Errno::EINVAL`] if the range is outside the flash,
    /// [`Errno::EACCES`] if it is protected, or [`Errno::ENODEV`] if the flash
    /// is not ready.
    ///
    /// # Safety
    ///
    /// The range is the caller's: it holds no code that runs from the flash,
    /// nor data that anything else uses.
    pub unsafe fn write(self, addr: u32, data: &[u8]) -> Result<()> {
        // SAFETY: the device is valid, the data is read during the call, and
        // the range is the caller's.
        Errno::result(unsafe {
            sys::pbl_flash_write(self.0, addr, data.as_ptr().cast(), data.len() as _)
        })
    }

    /// Erases a range, which starts at a subsector, its length rounded up to
    /// one. Waits for it to be done.
    ///
    /// Fails as [`Flash::write`], and with [`Errno::EINVAL`] if `addr` is not
    /// aligned.
    ///
    /// # Safety
    ///
    /// As for [`Flash::write`], for all of the subsectors the range touches.
    pub unsafe fn erase(self, addr: u32, len: usize) -> Result<()> {
        // SAFETY: the device is valid, and the range is the caller's.
        Errno::result(unsafe { sys::pbl_flash_erase(self.0, addr, len as _) })
    }

    /// Whether the flash is ready and a range of it is erased.
    pub fn is_erased(self, addr: u32, len: usize) -> bool {
        // SAFETY: the device is valid.
        unsafe { sys::pbl_flash_is_erased(self.0, addr, len as _) }
    }

    /// The CRC-32 of a range, with `CONFIG_FLASH_CRC`.
    ///
    /// Fails as [`Flash::read`].
    pub fn crc32(self, addr: u32, len: usize) -> Result<u32> {
        let mut crc = 0;
        // SAFETY: the device is valid, and the CRC is written during the call.
        Errno::result(unsafe { sys::pbl_flash_crc32(self.0, addr, len as _, &mut crc) })?;
        Ok(crc)
    }
}
