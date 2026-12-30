/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/sensor/temperature/stm32f4_adc.h>
#include <pbl/kernel/time.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

// Internal channels of ADC1
#define CHANNEL_VREFINT 17U
#define CHANNEL_VSENSE  18U

// The calibration temperatures, in millidegrees
#define CAL1_MC 30000
#define CAL2_MC 110000

const struct pbl_sensor_chan pbl_temp_stm32f4_adc_chans[1] = {
  PBL_SENSOR_CHAN(PBL_SENSOR_TEMP, PBL_SENSOR_MOD_NONE, 0, PBL_SENSOR_FMT_S32_LE, 1, 1, -3, 0),
};

static const struct pbl_temp_stm32f4_adc *prv_temp(const struct pbl_sensor *sensor) {
  return PBL_CONTAINER_OF(sensor, const struct pbl_temp_stm32f4_adc, sensor);
}

static int prv_init(const struct pbl_sensor *dev) {
  const struct pbl_temp_stm32f4_adc *temp = prv_temp(dev);
  struct pbl_temp_stm32f4_adc_state *st = temp->state;
  int ret;

  ret = pbl_nvmem_cell_read(&temp->ts_cal1, &st->ts_cal1, sizeof(st->ts_cal1));
  if (ret != 0) {
    return ret;
  }

  ret = pbl_nvmem_cell_read(&temp->ts_cal2, &st->ts_cal2, sizeof(st->ts_cal2));
  if (ret != 0) {
    return ret;
  }

  ret = pbl_nvmem_cell_read(&temp->vrefint, &st->vrefint_cal, sizeof(st->vrefint_cal));
  if (ret != 0) {
    return ret;
  }

  return (st->ts_cal2 > st->ts_cal1 && st->vrefint_cal != 0U) ? 0 : -EINVAL;
}

// The sensor as it would read at 3.3 V: its ratio to VREFINT, scaled by VREFINT at 3.3 V,
// whatever VREF+ is, then a line through the two calibration points
static int prv_read(const struct pbl_sensor *dev, enum pbl_sensor_type type,
                    struct pbl_sensor_frame *frame) {
  const struct pbl_temp_stm32f4_adc *temp = prv_temp(dev);
  const struct pbl_temp_stm32f4_adc_state *st = temp->state;
  const struct pbl_adc_channel vsense = PBL_ADC_CHANNEL(temp->adc, CHANNEL_VSENSE);
  const struct pbl_adc_channel vrefint = PBL_ADC_CHANNEL(temp->adc, CHANNEL_VREFINT);
  int32_t sense_uv;
  int32_t ref_uv;
  int64_t raw;
  int ret;

  ret = pbl_adc_read(&vrefint, &ref_uv);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_adc_read(&vsense, &sense_uv);
  if (ret != 0) {
    return ret;
  }

  if (ref_uv <= 0) {
    return -EIO;
  }

  raw = (int64_t)sense_uv * st->vrefint_cal / ref_uv;
  pbl_put_le32(
      (uint32_t)(CAL1_MC + (raw - st->ts_cal1) * (CAL2_MC - CAL1_MC) / (st->ts_cal2 - st->ts_cal1)),
      frame->data);
  frame->chans = pbl_temp_stm32f4_adc_chans;
  frame->num_chans = PBL_ARRAY_SIZE(pbl_temp_stm32f4_adc_chans);
  frame->timestamp_us = pbl_uptime_us();

  return 0;
}

const struct pbl_sensor_ops pbl_temp_stm32f4_adc_ops = {
  .init = prv_init,
  .read = prv_read,
};

#include PBL_DT_INSTANCES(st_stm32f4_adc_core)
