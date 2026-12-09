/* SPDX-FileCopyrightText: 2025 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/gpio.h>
#include <pbl/drivers/haptics/driver.h>
#include <pbl/drivers/haptics/drv2604.h>
#include <pbl/drivers/i2c.h>
#include <pbl/kernel/delay.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

#include <dt-bindings/input/ti-drv260x.h>

PBL_LOG_MODULE_DEFINE(driver_haptics_drv2604, CONFIG_DRIVER_HAPTICS_LOG_LEVEL);

#define DRV2604_STATUS                      0x00
#define DRV2604_STATUS_DIAG_RESULT          PBL_BIT(3)
#define DRV2604_MODE                        0x01
#define DRV2604_MODE_MODE_MASK              PBL_GENMASK(2, 0)
#define DRV2604_MODE_TRIGGER                PBL_FIELD_PREP(DRV2604_MODE_MODE_MASK, 0x0)
#define DRV2604_MODE_RTP                    PBL_FIELD_PREP(DRV2604_MODE_MODE_MASK, 0x5)
#define DRV2604_MODE_AUTOCAL                PBL_FIELD_PREP(DRV2604_MODE_MODE_MASK, 0x7)
#define DRV2604_MODE_STANDBY                PBL_BIT(6)
#define DRV2604_RTP_INPUT                   0x02
#define DRV2604_GO                          0x0C
#define DRV2604_GO_GO                       PBL_BIT(0)
#define DRV2604_RATED_VOLTAGE               0x16
#define DRV2604_OD_CLAMP                    0x17
#define DRV2604_A_CAL_COMP                  0x18
#define DRV2604_A_CAL_BEMF                  0x19
#define DRV2604_FBCTL                       0x1A
#define DRV2604_FBCTL_LRA                   PBL_BIT(7)
#define DRV2604_FBCTL_FB_BRAKE_FACTOR_MASK  PBL_GENMASK(6, 4)
#define DRV2604_FBCTL_FB_BRAKE_FACTOR(n)    PBL_FIELD_PREP(DRV2604_FBCTL_FB_BRAKE_FACTOR_MASK, (n))
#define DRV2604_FBCTL_LOOP_GAIN_MASK        PBL_GENMASK(3, 2)
#define DRV2604_FBCTL_LOOP_GAIN(n)          PBL_FIELD_PREP(DRV2604_FBCTL_LOOP_GAIN_MASK, (n))
#define DRV2604_FBCTL_BEMF_GAIN_MASK        PBL_GENMASK(1, 0)
#define DRV2604_FBCTL_BEMF_GAIN(n)          PBL_FIELD_PREP(DRV2604_FBCTL_BEMF_GAIN_MASK, (n))
#define DRV2604_CONTROL1                    0x1B
#define DRV2604_CONTROL1_STARTUP_BOOST      PBL_BIT(7)
#define DRV2604_CONTROL1_DRIVE_TIME_MASK    PBL_GENMASK(4, 0)
#define DRV2604_CONTROL1_DRIVE_TIME(n)      PBL_FIELD_PREP(DRV2604_CONTROL1_DRIVE_TIME_MASK, (n))
#define DRV2604_CONTROL2                    0x1C
#define DRV2604_CONTROL2_BIDIR_INPUT        PBL_BIT(7)
#define DRV2604_CONTROL2_BRAKE_STABILIZER   PBL_BIT(6)
#define DRV2604_CONTROL2_SAMPLE_TIME_MASK   PBL_GENMASK(5, 4)
#define DRV2604_CONTROL2_SAMPLE_TIME(n)     PBL_FIELD_PREP(DRV2604_CONTROL2_SAMPLE_TIME_MASK, (n))
#define DRV2604_CONTROL2_BLANKING_TIME_MASK PBL_GENMASK(3, 2)
#define DRV2604_CONTROL2_BLANKING_TIME(n)   PBL_FIELD_PREP(DRV2604_CONTROL2_BLANKING_TIME_MASK, (n))
#define DRV2604_CONTROL2_IDISS_TIME_MASK    PBL_GENMASK(1, 0)
#define DRV2604_CONTROL2_IDISS_TIME(n)      PBL_FIELD_PREP(DRV2604_CONTROL2_IDISS_TIME_MASK, (n))
#define DRV2604_CONTROL4                    0x1E
#define DRV2604_CONTROL4_AUTO_CAL_TIME_MASK PBL_GENMASK(5, 4)
#define DRV2604_CONTROL4_AUTO_CAL_TIME(n)   PBL_FIELD_PREP(DRV2604_CONTROL4_AUTO_CAL_TIME_MASK, (n))

#define DRV2604_FBCTL_LRA_CFG                                                          \
  (DRV2604_FBCTL_LRA | DRV2604_FBCTL_FB_BRAKE_FACTOR(2) | DRV2604_FBCTL_LOOP_GAIN(2) | \
   DRV2604_FBCTL_BEMF_GAIN(2))
#define DRV2604_CONTROL1_CFG \
  (DRV2604_CONTROL1_STARTUP_BOOST | DRV2604_CONTROL1_DRIVE_TIME(0x10 /* 2.1 ms */))
#define DRV2604_CONTROL2_CFG                                             \
  (DRV2604_CONTROL2_BIDIR_INPUT | DRV2604_CONTROL2_BRAKE_STABILIZER |    \
   DRV2604_CONTROL2_SAMPLE_TIME(3) | DRV2604_CONTROL2_BLANKING_TIME(1) | \
   DRV2604_CONTROL2_IDISS_TIME(1))

#define DRV2604_A_CAL_COMP_DEFAULT 0x0D
#define DRV2604_A_CAL_BEMF_DEFAULT 0x80

// With a zero input the closed loop brakes the actuator
#define DRV2604_BRAKE_MS 20

// AUTO_CAL_TIME of 3 takes up to 1.2 s
#define DRV2604_AUTOCAL_POLL_MS 50
#define DRV2604_AUTOCAL_RETRIES 40

// A_CAL_COMP, A_CAL_BEMF and BEMF_GAIN
#define DRV2604_CALIBRATION_SIZE 3U

static const struct pbl_haptics_drv2604 *prv_get(const struct pbl_haptics *haptics) {
  return PBL_CONTAINER_OF(haptics, const struct pbl_haptics_drv2604, haptics);
}

static int prv_read_register(const struct pbl_haptics_drv2604 *dev, uint8_t reg, uint8_t *val) {
  int ret;

  ret = pbl_i2c_reg_read_byte(&dev->i2c, reg, val);

  return ret;
}

static int prv_write_register(const struct pbl_haptics_drv2604 *dev, uint8_t reg, uint8_t val) {
  const uint8_t buf[2] = {reg, val};
  int ret;

  ret = pbl_i2c_write(&dev->i2c, buf, sizeof(buf));

  return ret;
}

static int prv_write_registers(const struct pbl_haptics_drv2604 *dev, const uint8_t (*regs)[2],
                               size_t count) {
  int ret;

  for (size_t i = 0; i < count; i++) {
    ret = prv_write_register(dev, regs[i][0], regs[i][1]);
    if (ret != 0) {
      PBL_LOG_ERR("Could not write register 0x%02x (%d)", regs[i][0], ret);
      return ret;
    }
  }

  return 0;
}

static int prv_init(const struct pbl_haptics *haptics) {
  const struct pbl_haptics_drv2604 *dev = prv_get(haptics);
  const uint8_t config[][2] = {
    {DRV2604_MODE, DRV2604_MODE_TRIGGER},
    {DRV2604_FBCTL, DRV2604_FBCTL_LRA_CFG},
    {DRV2604_RATED_VOLTAGE, dev->rated_voltage},
    {DRV2604_OD_CLAMP, dev->od_clamp},
    {DRV2604_A_CAL_COMP, DRV2604_A_CAL_COMP_DEFAULT},
    {DRV2604_A_CAL_BEMF, DRV2604_A_CAL_BEMF_DEFAULT},
    {DRV2604_CONTROL1, DRV2604_CONTROL1_CFG},
    {DRV2604_CONTROL2, DRV2604_CONTROL2_CFG},
    {DRV2604_MODE, DRV2604_MODE_STANDBY | DRV2604_MODE_TRIGGER},
  };
  uint8_t status;
  int ret;

  // Only LRAs are supported
  if ((dev->mode != DRV260X_LRA_MODE) && (dev->mode != DRV260X_LRA_NO_CAL_MODE)) {
    PBL_LOG_ERR("Unsupported mode %u", dev->mode);
    return -ENOTSUP;
  }

  ret = pbl_gpio_configure(&dev->enable, PBL_GPIO_OUTPUT_ACTIVE);
  if (ret != 0) {
    return ret;
  }

  ret = prv_read_register(dev, DRV2604_STATUS, &status);
  if (ret != 0) {
    PBL_LOG_ERR("Could not read the status (%d)", ret);
    (void)pbl_gpio_set(&dev->enable, false);
    return -ENODEV;
  }

  ret = prv_write_registers(dev, config, PBL_ARRAY_SIZE(config));

  // Disabling the chip keeps its registers
  (void)pbl_gpio_set(&dev->enable, false);

  return ret;
}

// The RTP input is signed (BIDIR_INPUT)
static int prv_on(const struct pbl_haptics *haptics, uint8_t amplitude) {
  const struct pbl_haptics_drv2604 *dev = prv_get(haptics);
  int ret;

  ret = pbl_gpio_set(&dev->enable, true);
  if (ret != 0) {
    return ret;
  }

  ret = prv_write_register(dev, DRV2604_MODE, DRV2604_MODE_RTP);
  if (ret != 0) {
    return ret;
  }

  ret = prv_write_register(dev, DRV2604_RTP_INPUT, (uint8_t)(amplitude * 0x7F / 100));
  if (ret != 0) {
    return ret;
  }

  dev->state->on = true;

  return 0;
}

static int prv_off(const struct pbl_haptics *haptics) {
  const struct pbl_haptics_drv2604 *dev = prv_get(haptics);
  int ret;

  if (dev->state->on) {
    ret = prv_write_register(dev, DRV2604_RTP_INPUT, 0U);
    if (ret == 0) {
      pbl_sleep_ms(DRV2604_BRAKE_MS);
    }
  }

  // Standby too, in case the enable line is not connected
  ret = prv_write_register(dev, DRV2604_MODE, DRV2604_MODE_STANDBY | DRV2604_MODE_RTP);

  (void)pbl_gpio_set(&dev->enable, false);

  dev->state->on = false;

  return ret;
}

static int prv_wait_autocal(const struct pbl_haptics_drv2604 *dev) {
  uint8_t val;
  int ret;

  for (unsigned int i = 0; i < DRV2604_AUTOCAL_RETRIES; i++) {
    pbl_sleep_ms(DRV2604_AUTOCAL_POLL_MS);

    ret = prv_read_register(dev, DRV2604_GO, &val);
    if (ret != 0) {
      return ret;
    }

    if ((val & DRV2604_GO_GO) == 0U) {
      return 0;
    }
  }

  return -ETIMEDOUT;
}

static int prv_autocal(const struct pbl_haptics_drv2604 *dev, uint8_t *data) {
  const uint8_t autocal[][2] = {
    {DRV2604_MODE, DRV2604_MODE_AUTOCAL},
    {DRV2604_FBCTL,
     DRV2604_FBCTL_LRA | DRV2604_FBCTL_FB_BRAKE_FACTOR(2) | DRV2604_FBCTL_LOOP_GAIN(2)},
    {DRV2604_RATED_VOLTAGE, dev->rated_voltage},
    {DRV2604_OD_CLAMP, dev->od_clamp},
    {DRV2604_CONTROL1, DRV2604_CONTROL1_CFG},
    {DRV2604_CONTROL2, DRV2604_CONTROL2_CFG},
    {DRV2604_CONTROL4, DRV2604_CONTROL4_AUTO_CAL_TIME(3)},
    {DRV2604_GO, DRV2604_GO_GO},
  };
  uint8_t val;
  int ret;

  ret = prv_write_registers(dev, autocal, PBL_ARRAY_SIZE(autocal));
  if (ret != 0) {
    return ret;
  }

  ret = prv_wait_autocal(dev);
  if (ret != 0) {
    return ret;
  }

  ret = prv_read_register(dev, DRV2604_STATUS, &val);
  if (ret != 0) {
    return ret;
  }

  if ((val & DRV2604_STATUS_DIAG_RESULT) != 0U) {
    return -EIO;
  }

  ret = prv_read_register(dev, DRV2604_A_CAL_COMP, &data[0]);
  if (ret != 0) {
    return ret;
  }

  ret = prv_read_register(dev, DRV2604_A_CAL_BEMF, &data[1]);
  if (ret != 0) {
    return ret;
  }

  ret = prv_read_register(dev, DRV2604_FBCTL, &val);
  if (ret != 0) {
    return ret;
  }

  data[2] = PBL_FIELD_GET(DRV2604_FBCTL_BEMF_GAIN_MASK, val);

  return 0;
}

static int prv_write_calibration(const struct pbl_haptics_drv2604 *dev, uint8_t comp, uint8_t bemf,
                                 uint8_t bemf_gain) {
  const uint8_t regs[][2] = {
    {DRV2604_A_CAL_COMP, comp},
    {DRV2604_A_CAL_BEMF, bemf},
    {DRV2604_FBCTL, DRV2604_FBCTL_LRA | DRV2604_FBCTL_FB_BRAKE_FACTOR(2) |
                        DRV2604_FBCTL_LOOP_GAIN(2) | DRV2604_FBCTL_BEMF_GAIN(bemf_gain)},
  };

  return prv_write_registers(dev, regs, PBL_ARRAY_SIZE(regs));
}

static int prv_calibrate(const struct pbl_haptics *haptics, uint8_t *data, size_t *len) {
  const struct pbl_haptics_drv2604 *dev = prv_get(haptics);
  int ret;
  int ret_standby;

  if (dev->mode == DRV260X_LRA_NO_CAL_MODE) {
    return -ENOTSUP;
  }

  ret = pbl_gpio_set(&dev->enable, true);
  if (ret != 0) {
    return ret;
  }

  ret = prv_autocal(dev, data);
  if (ret != 0) {
    PBL_LOG_ERR("Calibration failed (%d)", ret);
    (void)prv_write_calibration(dev, DRV2604_A_CAL_COMP_DEFAULT, DRV2604_A_CAL_BEMF_DEFAULT, 2U);
  }

  ret_standby = prv_write_register(dev, DRV2604_MODE, DRV2604_MODE_STANDBY | DRV2604_MODE_RTP);
  (void)pbl_gpio_set(&dev->enable, false);
  dev->state->on = false;
  if (ret != 0) {
    return ret;
  }
  if (ret_standby != 0) {
    return ret_standby;
  }

  *len = DRV2604_CALIBRATION_SIZE;

  return 0;
}

static int prv_set_calibration(const struct pbl_haptics *haptics, const uint8_t *data, size_t len) {
  const struct pbl_haptics_drv2604 *dev = prv_get(haptics);
  int ret;
  int ret_enable;

  if (len != DRV2604_CALIBRATION_SIZE || data[2] > DRV2604_FBCTL_BEMF_GAIN_MASK) {
    return -EINVAL;
  }

  if (dev->state->on) {
    return -EBUSY;
  }

  ret = pbl_gpio_set(&dev->enable, true);
  if (ret != 0) {
    return ret;
  }

  ret = prv_write_calibration(dev, data[0], data[1], data[2]);

  // Disabling the chip keeps its registers
  ret_enable = pbl_gpio_set(&dev->enable, false);
  if (ret != 0) {
    return ret;
  }

  return ret_enable;
}

const struct pbl_haptics_ops pbl_haptics_drv2604_ops = {
  .init = prv_init,
  .on = prv_on,
  .off = prv_off,
  .calibrate = prv_calibrate,
  .set_calibration = prv_set_calibration,
};

#include PBL_DT_INSTANCES(ti_drv2604)
