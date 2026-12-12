/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/drivers/display/driver.h>
#include <pbl/drivers/display/panel/ls013b7dd02.h>

static const struct pbl_display s_display = {
  .props = {
    .width = 260,
    .height = 260,
    .round_mask = pbl_panel_ls013b7dd02_round_mask,
  },
};

const struct pbl_display *const DISPLAY = &s_display;

const struct pbl_display_props *pbl_display_get_props(const struct pbl_display *disp) {
  return &disp->props;
}

uint16_t pbl_display_round_inset(const struct pbl_display *disp, uint16_t y) {
  const struct pbl_display_props *props = &disp->props;

  return props->round_mask[(y < props->height / 2) ? y : (props->height - 1 - y)];
}
