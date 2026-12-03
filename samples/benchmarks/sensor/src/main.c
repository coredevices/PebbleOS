/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <inttypes.h>
#include <stdio.h>

#include <pbl/drivers/sensor/driver.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/time.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/size.h>

#define FRAMES     32U
#define ITERATIONS 200U
#define STRIDE     8U

/* An IMU-like frame: accel X, Y, Z as S16 LE at 0.122 mg per count, temperature as S16 LE. */
static const struct pbl_sensor_chan s_chans[] = {
  PBL_SENSOR_CHAN(PBL_SENSOR_ACCEL, PBL_SENSOR_MOD_X, 0, PBL_SENSOR_FMT_S16_LE, 4000 / 10 * 196133,
                  2 * 32768, -6, 0),
  PBL_SENSOR_CHAN(PBL_SENSOR_ACCEL, PBL_SENSOR_MOD_Y, 2, PBL_SENSOR_FMT_S16_LE, 4000 / 10 * 196133,
                  2 * 32768, -6, 0),
  PBL_SENSOR_CHAN(PBL_SENSOR_ACCEL, PBL_SENSOR_MOD_Z, 4, PBL_SENSOR_FMT_S16_LE, 4000 / 10 * 196133,
                  2 * 32768, -6, 0),
  PBL_SENSOR_CHAN(PBL_SENSOR_TEMP, PBL_SENSOR_MOD_NONE, 6, PBL_SENSOR_FMT_S16_LE, 1000, 256, -3,
                  25000),
};

static const struct pbl_sensor_ops s_ops;

/* Mounted turned a quarter: device X is sensor -Y, device Y is sensor X. */
PBL_SENSOR_STATE_DEFINE(s_bench);
static const struct pbl_sensor s_bench =
    PBL_SENSOR_INIT(s_bench, "bench", nullptr, &s_ops, s_chans, 0,
                    PBL_SENSOR_MOUNT_MATRIX(0, -1, 0, 1, 0, 0, 0, 0, 1));

static uint8_t s_data[FRAMES * STRIDE];
static int32_t s_raw[FRAMES * 3];
static int32_t s_out[FRAMES * 3];

static const struct pbl_sensor_batch s_batch = {
  .data = s_data,
  .chans = s_chans,
  .num_chans = PBL_ARRAY_SIZE(s_chans),
  .stride = STRIDE,
  .num_frames = FRAMES,
};

/* Runs body ITERATIONS times over the batch and reports the average and best time per frame. */
#define BENCH(name, body)                                                                    \
  do {                                                                                       \
    uint32_t _total = 0;                                                                     \
    uint32_t _best = UINT32_MAX;                                                             \
    for (unsigned int _i = 0; _i < ITERATIONS; _i++) {                                       \
      uint32_t _start = pbl_cycle_get_32();                                                  \
      body;                                                                                  \
      uint32_t _cycles = pbl_cycle_get_32() - _start;                                        \
      _total += _cycles;                                                                     \
      _best = _cycles < _best ? _cycles : _best;                                             \
    }                                                                                        \
    printf("bench: %s: avg %" PRIu32 " cycles/frame, best %" PRIu32 " cycles/frame\n", name, \
           _total / ITERATIONS / FRAMES, _best / FRAMES);                                    \
  } while (0)

int main(void) {
  /* Time to attach a console after flashing a device. */
  pbl_sleep_ms(3000);

  for (unsigned int i = 0; i < FRAMES; i++) {
    pbl_put_le16((uint16_t)(1000 + i), &s_data[i * STRIDE]);
    pbl_put_le16((uint16_t)(-2000 - (int)i), &s_data[i * STRIDE + 2]);
    pbl_put_le16((uint16_t)8192, &s_data[i * STRIDE + 4]);
    pbl_put_le16((uint16_t)(i * 16), &s_data[i * STRIDE + 6]);
  }

  printf("bench: %u frames per batch, %" PRIu32 " cycles per second\n", FRAMES,
         pbl_cycles_per_sec());

#ifdef PBL_SENSOR_SPEC
  BENCH("decode accel, mm/s2",
        pbl_sensor_decode(&s_bench, &s_batch, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL), 1000U, 0U, FRAMES,
                          s_out));
  BENCH("decode accel, um/s2",
        pbl_sensor_decode(&s_bench, &s_batch, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL), 1000000U, 0U,
                          FRAMES, s_out));
  BENCH("decode accel X, mm/s2",
        pbl_sensor_decode(&s_bench, &s_batch, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL, PBL_SENSOR_MOD_X),
                          1000U, 0U, FRAMES, s_out));
  BENCH("decode temp, mC", pbl_sensor_decode(&s_bench, &s_batch, PBL_SENSOR_SPEC(PBL_SENSOR_TEMP),
                                             1000U, 0U, FRAMES, s_out));
  BENCH("decode raw accel",
        pbl_sensor_decode_raw(&s_batch, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL), 0U, FRAMES, s_raw));
  BENCH("convert accel, mm/s2", pbl_sensor_convert(&s_batch, PBL_SENSOR_SPEC(PBL_SENSOR_ACCEL),
                                                   1000U, FRAMES, s_raw, s_out));
  BENCH("mount apply", pbl_sensor_mount_apply(&s_bench, FRAMES, s_out));
#else
  /* The class before SI units: micro-g, no raw path. */
  BENCH("decode accel, ug", pbl_sensor_decode(&s_bench, &s_batch, PBL_SENSOR_ACCEL,
                                              PBL_SENSOR_MOD_NONE, 0U, FRAMES, s_out));
  BENCH("decode accel X, ug", pbl_sensor_decode(&s_bench, &s_batch, PBL_SENSOR_ACCEL,
                                                PBL_SENSOR_MOD_X, 0U, FRAMES, s_out));
  BENCH("decode temp, mC", pbl_sensor_decode(&s_bench, &s_batch, PBL_SENSOR_TEMP,
                                             PBL_SENSOR_MOD_NONE, 0U, FRAMES, s_out));
#endif

  printf("Sample done\n");

  return 0;
}
