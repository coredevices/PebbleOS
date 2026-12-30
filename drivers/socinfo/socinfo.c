/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/socinfo/driver.h>

PBL_DEVICE_CLASS_DEFINE(pbl_socinfo_class, "socinfo");

size_t pbl_socinfo_get_unique_id_size(const struct pbl_socinfo *si) {
  return pbl_nvmem_cell_get_size(&si->uid);
}

int pbl_socinfo_get_unique_id(const struct pbl_socinfo *si, void *buf, size_t len) {
  if (!pbl_device_is_ready(&si->dev)) {
    return -ENODEV;
  }

  return pbl_nvmem_cell_read(&si->uid, buf, len);
}

#include PBL_DT_INSTANCES(nordic_nrf52832_ficr_socinfo)
#include PBL_DT_INSTANCES(st_stm32f4_otp_socinfo)
