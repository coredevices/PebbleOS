/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>

#include <pbl/shell/shell.h>

#include <pebble/applib/ui/vibes.h>
#include <pebble/core/event_loop.h>
#include <pebble/resource/resource.h>
#include <pebble/services/vibes/vibe_score.h>
#include <pebble/services/vibes/vibe_score_info.h>
#include <resource/resource_ids.auto.h>

// IDs are sparse and never reused, so walk a range that covers the catalog
#define SCORE_ID_MAX 64

static void prv_play(void *data) {
  const VibeScoreId id = (VibeScoreId)(uintptr_t)data;
  VibeScore *score;

  vibes_cancel();

  score = vibe_score_create_with_resource_system(SYSTEM_APP, vibe_score_info_get_resource_id(id));
  if (score == nullptr) {
    return;
  }

  vibe_score_do_vibe(score);
  vibe_score_destroy(score);
}

static void prv_stop(void *data) {
  vibes_cancel();
}

static int prv_cmd_list(const struct pbl_shell *sh, size_t argc, char **argv) {
  for (unsigned int id = 1; id <= SCORE_ID_MAX; id++) {
    if (vibe_score_info_is_valid(id) &&
        vibe_score_info_get_resource_id(id) != RESOURCE_ID_INVALID) {
      pbl_shell_print(sh, "%u: %s", id, vibe_score_info_get_name(id));
    }
  }

  return 0;
}

static int prv_cmd_play(const struct pbl_shell *sh, size_t argc, char **argv) {
  unsigned long id;

  if (pbl_shell_strtoul(argv[1], &id) != 0 || id > SCORE_ID_MAX || !vibe_score_info_is_valid(id) ||
      vibe_score_info_get_resource_id(id) == RESOURCE_ID_INVALID) {
    pbl_shell_error(sh, "invalid score '%s'", argv[1]);
    return -EINVAL;
  }

  launcher_task_add_callback(prv_play, (void *)(uintptr_t)id);

  return 0;
}

static int prv_cmd_stop(const struct pbl_shell *sh, size_t argc, char **argv) {
  launcher_task_add_callback(prv_stop, nullptr);

  return 0;
}

PBL_SHELL_SUBCMD_SET_CREATE(sub_vibe);
PBL_SHELL_SUBCMD_ADD(sub_pebble, vibe, sub_vibe, "Vibe scores", nullptr, 0, 0);
PBL_SHELL_SUBCMD_ADD(sub_vibe, list, nullptr, "List the vibe scores", prv_cmd_list, 0, 0);
PBL_SHELL_SUBCMD_ADD(sub_vibe, play, nullptr, "Play a vibe score <id>", prv_cmd_play, 2, 0);
PBL_SHELL_SUBCMD_ADD(sub_vibe, stop, nullptr, "Stop the vibe score playing", prv_cmd_stop, 0, 0);
