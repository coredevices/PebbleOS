/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>

#include <pbl/drivers/nvmem.h>
#include <pbl/util/bits.h>

#include <pebble/boot/bootbit.h>

static int prv_get(uint32_t *bits) {
  return pbl_nvmem_device_read(RETAINED, CONFIG_BOOT_BOOTBITS_OFFSET, sizeof(*bits), bits);
}

static int prv_update(uint32_t clear, uint32_t set) {
  uint32_t bits;
  int ret;

  ret = prv_get(&bits);
  if (ret != 0) {
    return ret;
  }

  bits = (bits & ~clear) | set;

  return pbl_nvmem_device_write(RETAINED, CONFIG_BOOT_BOOTBITS_OFFSET, sizeof(bits), &bits);
}

int bootbit_set(enum bootbit bit) {
  return prv_update(0U, PBL_BIT(bit));
}

int bootbit_clear(enum bootbit bit) {
  return prv_update(PBL_BIT(bit), 0U);
}

bool bootbit_test(enum bootbit bit) {
  uint32_t bits;

  return prv_get(&bits) == 0 && (bits & PBL_BIT(bit)) != 0U;
}
