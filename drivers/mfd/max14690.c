/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/mfd/max14690.h>
#include <pbl/util/bits.h>

#define MAX14690_CHIP_ID 0x00U

#define MAX14690_CHIP_ID_VALUE 0x01U

// The input, and its divider: 4:1 is 0, 1:1 is 3
#define MAX14690_MON_CFG             0x19U
#define MAX14690_MON_CFG_CTR_MASK    PBL_GENMASK(2, 0)
#define MAX14690_MON_CFG_RATIO_MASK  PBL_GENMASK(5, 4)
#define MAX14690_MON_CFG_DIVIDER_MAX 4U

int pbl_mfd_max14690_read(const struct pbl_mfd_max14690 *pmic, uint8_t reg, uint8_t *val) {
  return pbl_i2c_reg_read_byte(&pmic->i2c, reg, val);
}

int pbl_mfd_max14690_update(const struct pbl_mfd_max14690 *pmic, uint8_t reg, uint8_t mask,
                            uint8_t val) {
  return pbl_i2c_reg_update_byte(&pmic->i2c, reg, mask, val);
}

int pbl_mfd_max14690_mon_select(const struct pbl_mfd_max14690 *pmic,
                                enum pbl_mfd_max14690_mon input, uint8_t divider) {
  if (divider == 0U || divider > MAX14690_MON_CFG_DIVIDER_MAX) {
    return -EINVAL;
  }

  return pbl_mfd_max14690_update(
      pmic, MAX14690_MON_CFG, MAX14690_MON_CFG_CTR_MASK | MAX14690_MON_CFG_RATIO_MASK,
      PBL_FIELD_PREP(MAX14690_MON_CFG_CTR_MASK, input) |
          PBL_FIELD_PREP(MAX14690_MON_CFG_RATIO_MASK, MAX14690_MON_CFG_DIVIDER_MAX - divider));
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
