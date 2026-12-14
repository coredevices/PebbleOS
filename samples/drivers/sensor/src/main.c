/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include <pbl/console/console.h>
#include <pbl/drivers/sensor.h>

static const char *const s_types[PBL_SENSOR_TYPE_COUNT] = {
  [PBL_SENSOR_ACCEL] = "accelerometer", [PBL_SENSOR_ANGL_VEL] = "gyroscope",
  [PBL_SENSOR_MAGN] = "magnetometer",   [PBL_SENSOR_TEMP] = "thermometer",
  [PBL_SENSOR_PRESSURE] = "barometer",  [PBL_SENSOR_ILLUMINANCE] = "illuminance",
};

/* Values are asked for at 1000 times the unit printed, which gets 3 decimals. */
static const struct {
  const char *unit;
  uint32_t scale;
} s_units[PBL_SENSOR_TYPE_COUNT] = {
  [PBL_SENSOR_ACCEL] = {"m/s2", 1000U},    [PBL_SENSOR_ANGL_VEL] = {"rad/s", 1000U},
  [PBL_SENSOR_MAGN] = {"uT", 1000000000U}, [PBL_SENSOR_TEMP] = {"C", 1000U},
  [PBL_SENSOR_PRESSURE] = {"kPa", 1U},     [PBL_SENSOR_ILLUMINANCE] = {"lx", 1000U},
};

static const char *prv_milli(char *buf, size_t size, int32_t val) {
  (void)snprintf(buf, size, "%s%u.%03u", val < 0 ? "-" : "", (unsigned int)(llabs(val) / 1000),
                 (unsigned int)(llabs(val) % 1000));
  return buf;
}

static void prv_print_values(const char *name, int type, const int32_t *val) {
  char x[16], y[16], z[16];

  if (pbl_sensor_num_values(PBL_SENSOR_SPEC(type)) == 3U) {
    printf("%s: %s: x=%s y=%s z=%s %s\n", name, s_types[type], prv_milli(x, sizeof(x), val[0]),
           prv_milli(y, sizeof(y), val[1]), prv_milli(z, sizeof(z), val[2]), s_units[type].unit);
  } else {
    printf("%s: %s: %s %s\n", name, s_types[type], prv_milli(x, sizeof(x), val[0]),
           s_units[type].unit);
  }
}

static void prv_read(const struct pbl_sensor *sensor, enum pbl_sensor_type type) {
  const char *name = pbl_sensor_get_name(sensor);
  int32_t val[3];
  int ret;

  /* No modifier: the whole vector of a vector type, the plain channel of a scalar one. */
  ret = pbl_sensor_read(sensor, PBL_SENSOR_SPEC(type), s_units[type].scale, val, nullptr);
  /* A saturated value is still a value. */
  if (ret != 0 && ret != -ERANGE) {
    fprintf(stderr, "%s: %s: read failed (%d)\n", name, s_types[type], ret);
    return;
  }

  prv_print_values(name, type, val);
}

int main(void) {
  const struct pbl_sensor *sensor = nullptr;
  unsigned int count = 0U;

  /* Every sensor the board describes, whether a role points at it or not. */
  while ((sensor = pbl_sensor_next(sensor)) != nullptr) {
    count++;
    if (!pbl_sensor_is_ready(sensor)) {
      printf("%s: not ready\n", pbl_sensor_get_name(sensor));
      continue;
    }

    for (int t = 0; t < PBL_SENSOR_TYPE_COUNT; t++) {
      if (pbl_sensor_has_type(sensor, t)) {
        prv_read(sensor, t);
      }
    }
  }

  printf("%u sensors\n", count);

  /* The sensor shell command does the rest by hand. */
  pbl_console_enable_prompt();

  printf("Sample done\n");

  return 0;
}
