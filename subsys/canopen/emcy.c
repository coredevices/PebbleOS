/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "canopen_internal.h"

#include <errno.h>
#include <string.h>

static uint8_t prv_register(const struct pbl_canopen *co) {
  uint8_t reg = 0U;

  for (uint8_t i = 0U; i < co->num_emcy_active; i++) {
    reg |= co->emcy_active[i].reg | PBL_CANOPEN__ERR_REG_GENERIC;
  }

  return reg;
}

static void prv_send(struct pbl_canopen *co, uint16_t code, uint8_t reg, const uint8_t *msef) {
  struct pbl_canopen__emcy emcy = {.code = code, .reg = reg};

  if (co->nmt != PBL_CANOPEN_NMT_PRE_OPERATIONAL && co->nmt != PBL_CANOPEN_NMT_OPERATIONAL) {
    return;
  }

  if (msef != nullptr) {
    memcpy(emcy.msef, msef, sizeof(emcy.msef));
  }
  co->tp->emcy_send(co, &emcy);
}

static void prv_history_add(struct pbl_canopen *co, uint16_t code) {
  const struct pbl_canopen_od *od = co->cfg.od;
  uint8_t count;

  if (od->num_errors == 0U) {
    return;
  }

  count = (uint8_t)pbl_canopen__od_get_u32(od, PBL_CANOPEN__IDX_ERRORS, 0U);
  if (count < od->num_errors) {
    count++;
  }
  for (uint8_t i = count; i > 1U; i--) {
    pbl_canopen__od_set_u32(od, PBL_CANOPEN__IDX_ERRORS, i,
                            pbl_canopen__od_get_u32(od, PBL_CANOPEN__IDX_ERRORS, i - 1U));
  }
  pbl_canopen__od_set_u32(od, PBL_CANOPEN__IDX_ERRORS, 1U, code);
  pbl_canopen__od_set_u32(od, PBL_CANOPEN__IDX_ERRORS, 0U, count);
}

void pbl_canopen__emcy_reset(struct pbl_canopen *co) {
  co->num_emcy_active = 0U;
}

int pbl_canopen__emcy_raise(struct pbl_canopen *co, uint16_t code, uint8_t reg,
                            const uint8_t *msef) {
  uint8_t err_reg;

  for (uint8_t i = 0U; i < co->num_emcy_active; i++) {
    if (co->emcy_active[i].code == code) {
      return -EALREADY;
    }
  }
  if (co->num_emcy_active == CONFIG_CANOPEN_EMCY_ACTIVE) {
    return -ENOSPC;
  }

  co->emcy_active[co->num_emcy_active++] = (struct pbl_canopen__emcy){.code = code, .reg = reg};
  err_reg = prv_register(co);
  pbl_canopen__od_set_u32(co->cfg.od, PBL_CANOPEN__IDX_ERROR_REG, 0U, err_reg);
  prv_history_add(co, code);
  prv_send(co, code, err_reg, msef);

  return 0;
}

int pbl_canopen__emcy_clear(struct pbl_canopen *co, uint16_t code) {
  uint8_t err_reg;
  uint8_t i;

  for (i = 0U; i < co->num_emcy_active; i++) {
    if (co->emcy_active[i].code == code) {
      break;
    }
  }
  if (i == co->num_emcy_active) {
    return -ENOENT;
  }

  co->num_emcy_active--;
  memmove(&co->emcy_active[i], &co->emcy_active[i + 1U],
          (co->num_emcy_active - i) * sizeof(co->emcy_active[0]));
  err_reg = prv_register(co);
  pbl_canopen__od_set_u32(co->cfg.od, PBL_CANOPEN__IDX_ERROR_REG, 0U, err_reg);
  prv_send(co, PBL_CANOPEN__EMCY_RESET, err_reg, nullptr);

  return 0;
}
