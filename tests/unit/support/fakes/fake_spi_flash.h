/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <setjmp.h>
#include <stddef.h>
#include <stdint.h>

/*!
  Initialize the fake SPI flash region.

  @param offset the offset at which this fake region of flash begins.
  @param length the length of this fake region of flash.
 */
void fake_spi_flash_init(uint32_t offset, uint32_t length);

//! Add data to the fake spi flash from a file on your local filesystem
void fake_spi_flash_populate_from_file(char *path, uint32_t offset);

//! Cleanup the fake SPI flash region, freeing all resources.
void fake_spi_flash_erase(void);

//! Cleanup the fake SPI flash region, freeing all resources.
void fake_spi_flash_cleanup(void);

//! Force the SPI flash to fail at some point in the future, jumping back to
//! the given jmp_buf when it does so. This is intended for use in verifying
//! the atomicity of algorithms which are purported to be so.
void fake_spi_flash_force_future_failure(int after_n_bytes, jmp_buf *retire_to);

#define FAKE_SPI_FLASH_OP_READ  (1U << 0)
#define FAKE_SPI_FLASH_OP_WRITE (1U << 1)
#define FAKE_SPI_FLASH_OP_ERASE (1U << 2)

//! Make the given operations (FAKE_SPI_FLASH_OP_* mask) return err when they touch
//! [begin, end), leaving the flash contents untouched. A mask of 0 stops the failures.
void fake_spi_flash_set_failure(uint32_t ops, uint32_t begin, uint32_t end, int err);

//! Make the writes whose data contains @p pattern fail with -EIO, leaving the flash untouched.
//! @p pattern must stay valid until this is called again; a @p len of 0 stops the failures.
void fake_spi_flash_fail_writes_containing(const void *pattern, size_t len);

void fake_flash_assert_untouched_outside(uint32_t begin, uint32_t end);

uint32_t fake_flash_read_count(void);
uint32_t fake_flash_write_count(void);
uint32_t fake_flash_erase_count(void);
