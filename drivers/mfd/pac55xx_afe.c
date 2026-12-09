/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/mfd/pac55xx_afe.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/sched.h>
#include <pbl/util/bits.h>

#define AFE_WRITE PBL_BIT(0)

#define AFE_PWRCTL          0x10U
#define AFE_PWRCTL_MCUALIVE PBL_BIT(6)
#define AFE_PWRCTL_HIB      PBL_BIT(7)
#define AFE_PSTATSET        0x12U
#define AFE_PSTATSET_PBEN   PBL_BIT(0)

// The supplies of the MCU go down well before this
#define HIBERNATE_ENTRY_US 100000U

void pbl_mfd_pac55xx_afe_lock(const struct pbl_mfd_pac55xx_afe *afe) {
  pbl_mutex_lock(&afe->state->lock, PBL_FOREVER);
}

void pbl_mfd_pac55xx_afe_unlock(const struct pbl_mfd_pac55xx_afe *afe) {
  pbl_mutex_unlock(&afe->state->lock);
}

int pbl_mfd_pac55xx_afe_read(const struct pbl_mfd_pac55xx_afe *afe, uint8_t reg, uint8_t *val) {
  uint8_t tx[2] = {(uint8_t)(reg << 1), 0U};
  uint8_t rx[2];
  struct pbl_spi_xfer xfer = {.tx_buf = tx, .rx_buf = rx, .len = sizeof(tx)};
  int ret;

  pbl_mfd_pac55xx_afe_lock(afe);
  ret = pbl_spi_transfer(&afe->spi, &xfer, 1U);
  pbl_mfd_pac55xx_afe_unlock(afe);
  if (ret != 0) {
    return ret;
  }

  *val = rx[1];

  return 0;
}

int pbl_mfd_pac55xx_afe_write(const struct pbl_mfd_pac55xx_afe *afe, uint8_t reg, uint8_t val) {
  uint8_t tx[2] = {(uint8_t)((reg << 1) | AFE_WRITE), val};
  struct pbl_spi_xfer xfer = {.tx_buf = tx, .len = sizeof(tx)};
  int ret;

  pbl_mfd_pac55xx_afe_lock(afe);
  ret = pbl_spi_transfer(&afe->spi, &xfer, 1U);
  pbl_mfd_pac55xx_afe_unlock(afe);

  return ret;
}

int pbl_mfd_pac55xx_afe_init(const struct pbl_device *dev) {
  const struct pbl_mfd_pac55xx_afe *afe =
      PBL_CONTAINER_OF(dev, const struct pbl_mfd_pac55xx_afe, dev);
  int ret;

  pbl_mutex_init(&afe->state->lock);

  ret = pbl_spi_setup(&afe->spi);
  if (ret != 0) {
    return ret;
  }

  // The MCU is up, the pull-downs released, also after a wake from hibernate mode
  ret = pbl_mfd_pac55xx_afe_write(afe, AFE_PWRCTL, AFE_PWRCTL_MCUALIVE);
  if (ret != 0) {
    return ret;
  }

  return (pbl_device_init_children(dev) == 0) ? 0 : -EIO;
}

void pbl_mfd_pac55xx_afe_power_off(enum pbl_sys_off_mode mode, void *user_data) {
  const struct pbl_mfd_pac55xx_afe *afe = user_data;
  uint8_t val;

  (void)mode;

  // SPI transfers need the scheduler
  if (!afe->system_power_controller || pbl_in_isr() || pbl_irq_is_locked() ||
      !pbl_kernel_is_running()) {
    return;
  }

  // Held low for 8 s, the push button also resets the MCU, so it is only enabled now
  if (afe->push_button) {
    if (pbl_mfd_pac55xx_afe_read(afe, AFE_PSTATSET, &val) != 0 ||
        pbl_mfd_pac55xx_afe_write(afe, AFE_PSTATSET, val | AFE_PSTATSET_PBEN) != 0) {
      return;
    }
  }

  // MCUALIVE off brings the pull-downs back, and no wake-up timer runs
  if (pbl_mfd_pac55xx_afe_write(afe, AFE_PWRCTL, AFE_PWRCTL_HIB) != 0) {
    return;
  }

  pbl_busy_wait_us(HIBERNATE_ENTRY_US);
}

#include PBL_DT_INSTANCES(qorvo_pac55723_afe)
