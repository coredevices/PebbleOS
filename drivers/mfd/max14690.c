/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/mfd/max14690.h>

#define MAX14690_CHIP_ID 0x00U

#define MAX14690_CHIP_ID_VALUE 0x01U

int pbl_mfd_max14690_read(const struct pbl_mfd_max14690 *pmic, uint8_t reg, uint8_t *val) {
  return pbl_i2c_reg_read_byte(&pmic->i2c, reg, val);
}

int pbl_mfd_max14690_update(const struct pbl_mfd_max14690 *pmic, uint8_t reg, uint8_t mask,
                            uint8_t val) {
  return pbl_i2c_reg_update_byte(&pmic->i2c, reg, mask, val);
}

int pbl_mfd_max14690_init(const struct pbl_device *dev) {
  const struct pbl_mfd_max14690 *pmic = PBL_CONTAINER_OF(dev, const struct pbl_mfd_max14690, dev);
  uint8_t id;
  int ret;

  ret = pbl_mfd_max14690_read(pmic, MAX14690_CHIP_ID, &id);
  if (ret != 0) {
    return ret;
  }

  if (id != MAX14690_CHIP_ID_VALUE) {
    return -ENODEV;
  }

  return (pbl_device_init_children(dev) == 0) ? 0 : -EIO;
}

#include PBL_DT_INSTANCES(maxim_max14690_max14690)
