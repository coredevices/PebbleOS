/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>

#include <pbl/drivers/haptics.h>
#include <pbl/kernel/delay.h>
#include <pbl/util/bits.h>
#include <pbl/util/size.h>

#define PULSE_MS 200
#define GAP_MS   300

static const char *const s_primitives[PBL_HAPTICS_PRIMITIVE_COUNT] = {
  [PBL_HAPTICS_PRIMITIVE_TICK] = "tick",
  [PBL_HAPTICS_PRIMITIVE_CLICK] = "click",
  [PBL_HAPTICS_PRIMITIVE_THUD] = "thud",
};

static int prv_pulse(uint8_t amplitude) {
  int ret;

  ret = pbl_haptics_on(HAPTICS, amplitude);
  if (ret != 0) {
    fprintf(stderr, "haptics: on failed (%d)\n", ret);
    return ret;
  }

  pbl_sleep_ms(PULSE_MS);

  ret = pbl_haptics_off(HAPTICS);
  if (ret != 0) {
    fprintf(stderr, "haptics: off failed (%d)\n", ret);
  }

  return ret;
}

int main(void) {
  const struct pbl_haptics_props *props = pbl_haptics_get_props(HAPTICS);
  static const uint8_t amplitudes[] = {PBL_HAPTICS_AMPLITUDE_MAX, 60, 30};
  uint32_t duration_ms;
  int ret;

  for (size_t i = 0; i < PBL_ARRAY_SIZE(amplitudes); i++) {
    ret = prv_pulse(amplitudes[i]);
    if (ret != 0) {
      return 1;
    }

    printf("haptics: pulse at %u\n", amplitudes[i]);
    pbl_sleep_ms(GAP_MS);
  }

  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_primitives); i++) {
    if ((props->primitives & PBL_BIT(i)) == 0U) {
      continue;
    }

    ret = pbl_haptics_play(HAPTICS, (enum pbl_haptics_primitive)i, PBL_HAPTICS_AMPLITUDE_MAX,
                           &duration_ms);
    if (ret != 0) {
      fprintf(stderr, "haptics: play failed (%d)\n", ret);
      return 1;
    }

    printf("haptics: %s, %u ms\n", s_primitives[i], (unsigned int)duration_ms);
    pbl_sleep_ms(duration_ms + GAP_MS);
  }

  printf("Sample done\n");

  return 0;
}
