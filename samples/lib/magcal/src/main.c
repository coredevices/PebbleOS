/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include <pbl/drivers/sensor.h>
#include <pbl/kernel/delay.h>
#include <pbl/magcal/magcal.h>
#include <pbl/sensing/sensing.h>

#define FREQ_MHZ   20000U
#define BATCH      20U
#define REPORT_S   2U
#define DURATION_S 30U

/* Samples are read in nT and calibrated in uT. */
#define SCALE_NT  1000000000U
#define NT_PER_UT 1000.0f

static const struct pbl_magcal_config s_config = PBL_MAGCAL_CONFIG_EARTH_UT;

/* Under the sensing lock of the magnetometer, which the client's callback runs with. */
static struct pbl_magcal s_cal;
static uint32_t s_fits;

static bool prv_notify(struct pbl_sensing_client *client) {
  int32_t nt[BATCH][3];
  uint16_t n;

  while ((n = pbl_sensing_read(client, &nt[0][0], BATCH, nullptr)) > 0U) {
    for (uint16_t k = 0U; k < n; k++) {
      const float ut[3] = {
        (float)nt[k][0] / NT_PER_UT, (float)nt[k][1] / NT_PER_UT, (float)nt[k][2] / NT_PER_UT
      };

      if (pbl_magcal_add(&s_cal, ut)) {
        s_fits++;
      }
    }
  }

  pbl_sensing_arm(client, BATCH);

  return true;
}

static struct pbl_sensing_client s_client = {
  .type = PBL_SENSOR_MAGN,
  .scale = SCALE_NT,
  .frequency_mhz = FREQ_MHZ,
  .batch = BATCH,
  .notify = prv_notify,
};

/* Tenths, as "-12.3": the console prints no floats. */
static const char *prv_tenths(char *buf, size_t size, float val) {
  int32_t t = (int32_t)(val * 10.0f + ((val < 0.0f) ? -0.5f : 0.5f));

  (void)snprintf(buf, size, "%s%u.%u", (t < 0) ? "-" : "", (unsigned int)(labs(t) / 10),
                 (unsigned int)(labs(t) % 10));
  return buf;
}

static void prv_print_offset(const struct pbl_magcal_params *params) {
  char x[16], y[16], z[16];

  if (params->order == 0U) {
    printf("magcal: no calibration\n");
    return;
  }

  printf("magcal: offset x=%s y=%s z=%s uT\n", prv_tenths(x, sizeof(x), params->offset[0]),
         prv_tenths(y, sizeof(y), params->offset[1]), prv_tenths(z, sizeof(z), params->offset[2]));

  for (int i = 0; (params->order == 10U) && (i < 3); i++) {
    printf("magcal: soft iron %4d %4d %4d permille\n", (int)(params->soft[i][0] * 1000.0f),
           (int)(params->soft[i][1] * 1000.0f), (int)(params->soft[i][2] * 1000.0f));
  }
}

int main(void) {
  struct pbl_magcal_params params;
  uint8_t coverage;
  uint32_t fits;
  char field[16];
  int ret;

  s_client.sensor = MAG;
  pbl_magcal_init(&s_cal, &s_config, nullptr);

  ret = pbl_sensing_client_add(&s_client);
  if (ret != 0) {
    fprintf(stderr, "magcal: reading the magnetometer failed (%d)\n", ret);
    return 1;
  }
  pbl_sensing_arm(&s_client, BATCH);

  printf("magcal: turn the device in every direction for %u s\n", DURATION_S);

  for (uint32_t t = REPORT_S; t <= DURATION_S; t += REPORT_S) {
    pbl_sleep_ms(REPORT_S * 1000U);

    pbl_sensing_lock(MAG);
    params = *pbl_magcal_get_params(&s_cal);
    coverage = pbl_magcal_get_coverage(&s_cal);
    fits = s_fits;
    pbl_sensing_unlock(MAG);

    if (params.order == 0U) {
      printf("magcal: %u/%u directions, no fit yet\n", coverage, PBL_MAGCAL_BINS);
    } else {
      printf("magcal: %u/%u directions, %u parameters, field %s uT, error %d permille, %u fits\n",
             coverage, PBL_MAGCAL_BINS, params.order,
             prv_tenths(field, sizeof(field), params.field), (int)(params.error * 1000.0f),
             (unsigned int)fits);
    }
  }

  pbl_sensing_client_remove(&s_client);

  prv_print_offset(&params);

  printf("Sample done\n");

  return 0;
}
