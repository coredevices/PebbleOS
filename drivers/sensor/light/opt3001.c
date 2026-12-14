/* SPDX-FileCopyrightText: 2025 Core Devices */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/i2c.h>
#include <pbl/drivers/regulator.h>
#include <pbl/drivers/sensor/driver.h>
#include <pbl/drivers/sensor/light/opt3001.h>
#include <pbl/kernel/time.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bits.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

#ifdef CONFIG_SENSOR_LIGHT_OPT3001_ALWAYS_ON
#define ALWAYS_ON true
#else
#define ALWAYS_ON false
#endif

PBL_LOG_MODULE_DEFINE(driver_light_opt3001, CONFIG_DRIVER_SENSOR_LIGHT_LOG_LEVEL);

#define OPT3001_RESULT                 0x00
#define OPT3001_RESULT_EXPONENT_MASK   PBL_GENMASK(15, 12)
#define OPT3001_RESULT_MANTISSA_MASK   PBL_GENMASK(11, 0)
#define OPT3001_CONFIG                 0x01
#define OPT3001_CONFIG_RANGE_MASK      PBL_GENMASK(15, 12)
#define OPT3001_CONFIG_RANGE_AUTO      0xCU
#define OPT3001_CONFIG_CONVTIME_800MS  PBL_BIT(11)
#define OPT3001_CONFIG_MODE_MASK       PBL_GENMASK(10, 9)
#define OPT3001_CONFIG_MODE_SINGLESHOT 0x1U
#define OPT3001_CONFIG_MODE_CONTINUOUS 0x3U
#define OPT3001_MFGID                  0x7E
#define OPT3001_MFGID_VAL              0x5449 /* "TI" */
#define OPT3001_DEVID                  0x7F
#define OPT3001_DEVID_VAL              0x3001

/* 83865.60 lx, the top of the highest full-scale range */
#define OPT3001_RANGE_MLX 83865600

const struct pbl_sensor_chan pbl_opt3001_chans[] = {
  PBL_SENSOR_CHAN(PBL_SENSOR_ILLUMINANCE, PBL_SENSOR_MOD_NONE, 0, PBL_SENSOR_FMT_S32_LE, 1, 1, -2,
                  0),
};

static const struct pbl_opt3001 *prv_get(const struct pbl_sensor *sensor) {
  return PBL_CONTAINER_OF(sensor, const struct pbl_opt3001, sensor);
}

static int prv_read_register(const struct pbl_opt3001 *dev, uint8_t reg, uint16_t *val) {
  uint8_t buf[2];
  int ret;

  ret = pbl_i2c_burst_read(&dev->i2c, reg, buf, sizeof(buf));
  if (ret != 0) {
    return ret;
  }

  *val = pbl_get_be16(buf);

  return 0;
}

static int prv_write_register(const struct pbl_opt3001 *dev, uint8_t reg, uint16_t val) {
  uint8_t buf[2];
  int ret;

  pbl_put_be16(val, buf);
  ret = pbl_i2c_burst_write(&dev->i2c, reg, buf, sizeof(buf));

  return ret;
}

static int prv_configure(const struct pbl_opt3001 *dev, uint8_t mode) {
  return prv_write_register(dev, OPT3001_CONFIG,
                            PBL_FIELD_PREP(OPT3001_CONFIG_RANGE_MASK, OPT3001_CONFIG_RANGE_AUTO) |
                                PBL_FIELD_PREP(OPT3001_CONFIG_CONVTIME_800MS, 0) |
                                PBL_FIELD_PREP(OPT3001_CONFIG_MODE_MASK, mode));
}

static int prv_probe(const struct pbl_opt3001 *dev) {
  uint16_t mfgid;
  uint16_t devid;
  int ret;

  ret = prv_read_register(dev, OPT3001_MFGID, &mfgid);
  if (ret != 0) {
    PBL_LOG_ERR("Could not read the manufacturer ID (%d)", ret);
    return -ENODEV;
  }

  ret = prv_read_register(dev, OPT3001_DEVID, &devid);
  if (ret != 0) {
    PBL_LOG_ERR("Could not read the device ID (%d)", ret);
    return -ENODEV;
  }

  if (mfgid != OPT3001_MFGID_VAL || devid != OPT3001_DEVID_VAL) {
    PBL_LOG_ERR("Unexpected manufacturer/device ID: 0x%04x/0x%04x", mfgid, devid);
    return -ENODEV;
  }

  if (ALWAYS_ON) {
    ret = prv_configure(dev, OPT3001_CONFIG_MODE_CONTINUOUS);
    if (ret != 0) {
      PBL_LOG_ERR("Could not start continuous conversions (%d)", ret);
      return ret;
    }
  }

  return 0;
}

static int prv_init(const struct pbl_sensor *sensor) {
  const struct pbl_opt3001 *dev = prv_get(sensor);
  int ret;

  ret = pbl_regulator_enable(dev->supply);
  if (ret != 0) {
    return ret;
  }

  ret = prv_probe(dev);
  if (ret != 0) {
    (void)pbl_regulator_disable(dev->supply);
  }

  return ret;
}

static int prv_read(const struct pbl_sensor *sensor, enum pbl_sensor_type type,
                    struct pbl_sensor_frame *frame) {
  const struct pbl_opt3001 *dev = prv_get(sensor);
  uint16_t result;
  int ret;

  if (!ALWAYS_ON) {
    ret = prv_configure(dev, OPT3001_CONFIG_MODE_SINGLESHOT);
    if (ret != 0) {
      return ret;
    }
  }

  ret = prv_read_register(dev, OPT3001_RESULT, &result);
  if (ret != 0) {
    return ret;
  }

  pbl_put_le32((uint32_t)PBL_FIELD_GET(OPT3001_RESULT_MANTISSA_MASK, result)
                   << PBL_FIELD_GET(OPT3001_RESULT_EXPONENT_MASK, result),
               frame->data);
  frame->chans = pbl_opt3001_chans;
  frame->num_chans = PBL_ARRAY_SIZE(pbl_opt3001_chans);
  frame->timestamp_us = pbl_uptime_us();

  return 0;
}

static int prv_attr_get(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                        enum pbl_sensor_attr attr, int32_t *val) {
  if (attr != PBL_SENSOR_ATTR_RANGE) {
    return -ENOTSUP;
  }

  *val = OPT3001_RANGE_MLX;

  return 0;
}

const struct pbl_sensor_ops pbl_opt3001_ops = {
  .init = prv_init,
  .read = prv_read,
  .attr_get = prv_attr_get,
};

#include PBL_DT_INSTANCES(ti_opt3001)
