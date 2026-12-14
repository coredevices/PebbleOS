/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/sensor/driver.h>
#include <pbl/drivers/sensor/sim.h>
#include <pbl/kernel/time.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/size.h>

/* 100 klx, direct sunlight */
#define ALS_SIM_RANGE_MLX 100000000

static const struct pbl_sensor_chan s_chans[] = {
  PBL_SENSOR_CHAN(PBL_SENSOR_ILLUMINANCE, PBL_SENSOR_MOD_NONE, 0, PBL_SENSOR_FMT_S32_LE, 1, 1, -3,
                  0),
};

static uint32_t s_millilux;

void pbl_als_sim_set(const struct pbl_sensor *sensor, uint32_t millilux) {
  s_millilux = millilux;
}

static int prv_read(const struct pbl_sensor *sensor, enum pbl_sensor_type type,
                    struct pbl_sensor_frame *frame) {
  pbl_put_le32(s_millilux, frame->data);
  frame->chans = s_chans;
  frame->num_chans = PBL_ARRAY_SIZE(s_chans);
  frame->timestamp_us = pbl_uptime_us();

  return 0;
}

static int prv_attr_get(const struct pbl_sensor *sensor, struct pbl_sensor_chan_spec spec,
                        enum pbl_sensor_attr attr, int32_t *val) {
  if (attr != PBL_SENSOR_ATTR_RANGE) {
    return -ENOTSUP;
  }

  *val = ALS_SIM_RANGE_MLX;

  return 0;
}

static const struct pbl_sensor_ops s_ops = {
  .read = prv_read,
  .attr_get = prv_attr_get,
};

PBL_SENSOR_STATE_DEFINE(pbl_als_sim);
const struct pbl_sensor pbl_als_sim =
    PBL_SENSOR_INIT(pbl_als_sim, "als", nullptr, &s_ops, s_chans, 0U, PBL_SENSOR_MOUNT_IDENTITY);
PBL_DEVICE_REGISTER(pbl_als_sim, &pbl_als_sim.dev);
