/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdio.h>

#include <pbl/drivers/haptics.h>
#include <pbl/haptics/player.h>
#include <pbl/kernel/sem.h>
#include <pbl/kernel/time.h>
#include <pbl/util/size.h>

#define TIMEOUT_S 5

/* Two clicks, a thud, then a pulse fading out in two steps. */
static const struct pbl_haptics_step s_pattern[] = {
  PBL_HAPTICS_STEP_PRIMITIVE(PBL_HAPTICS_PRIMITIVE_CLICK, 100),
  PBL_HAPTICS_STEP_PAUSE(150),
  PBL_HAPTICS_STEP_PRIMITIVE(PBL_HAPTICS_PRIMITIVE_CLICK, 100),
  PBL_HAPTICS_STEP_PAUSE(400),
  PBL_HAPTICS_STEP_PRIMITIVE(PBL_HAPTICS_PRIMITIVE_THUD, 100),
  PBL_HAPTICS_STEP_PAUSE(400),
  PBL_HAPTICS_STEP_ON(100, 200),
  PBL_HAPTICS_STEP_ON(50, 200),
};

static PBL_SEM_DEFINE(s_done, 0, 1);
static struct pbl_haptics_player s_player;

/* The callbacks run on a work queue while the pattern plays. */
static void prv_amplitude(struct pbl_haptics_player *player, uint8_t amplitude) {
  printf("haptics: amplitude %u\n", amplitude);
}

static void prv_done(struct pbl_haptics_player *player) {
  pbl_sem_give(&s_done);
}

static const struct pbl_haptics_player_listener s_listener = {
  .amplitude = prv_amplitude,
  .done = prv_done,
};

int main(void) {
  int ret;

  pbl_haptics_player_init(&s_player, HAPTICS, &s_listener);

  ret = pbl_haptics_player_play(&s_player, s_pattern, PBL_ARRAY_SIZE(s_pattern));
  if (ret != 0) {
    fprintf(stderr, "haptics: play failed (%d)\n", ret);
    return 1;
  }

  printf("haptics: playing %u steps\n", (unsigned int)PBL_ARRAY_SIZE(s_pattern));

  ret = pbl_sem_take(&s_done, PBL_SEC(TIMEOUT_S));
  if (ret != 0) {
    fprintf(stderr, "haptics: the pattern did not end (%d)\n", ret);
    pbl_haptics_player_stop(&s_player);
    return 1;
  }

  printf("haptics: pattern done\n");
  printf("Sample done\n");

  return 0;
}
