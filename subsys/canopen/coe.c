/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "canopen_internal.h"

#include <errno.h>
#include <string.h>

#include <pbl/kernel/time.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/misc.h>

#define COE_HDR_LEN 2U

#define COE_EMCY     0x1U
#define COE_SDO_REQ  0x2U
#define COE_SDO_RESP 0x3U
#define COE_SDO_INFO 0x8U

#define SDO_INFO_ERROR 0x07U

#define SDO_CCS_DOWNLOAD_INIT 1U
#define SDO_CCS_UPLOAD_INIT   2U
#define SDO_COMPLETE_ACCESS   PBL_BIT(4)
#define SDO_ABORT             0x80U

#define IDX_SM_TYPE   0x1c00U
#define IDX_RX_ASSIGN 0x1c12U
#define IDX_TX_ASSIGN 0x1c13U
#define IDX_SM_OUT    0x1c32U
#define IDX_SM_IN     0x1c33U

#define SUB_SYNC_TYPE      1U
#define SUB_SYNC_SUPPORTED 4U

#define SYNC_FREE_RUN 0U
#define SYNC_SM       1U
#define SYNC_DC_SYNC0 2U

#define SYNC_SUPPORTED_DC 0x0004U

static bool prv_mapping(uint16_t index) {
  return (index >= PBL_CANOPEN__IDX_RPDO_MAP && index < 0x1800U) ||
         (index >= PBL_CANOPEN__IDX_TPDO_MAP && index < 0x1c00U);
}

static void prv_coe_hdr(uint8_t *hdr, uint8_t service) {
  pbl_put_le16((uint16_t)(service << 12), hdr);
}

static void prv_send(struct pbl_canopen *co, size_t len) {
  (void)pbl_ethercat_mbx_send(&co->ecat.ec, PBL_ETHERCAT_MBX_COE, co->ecat.msg, len);
}

/* Mailbox */

static void prv_sdo_send(struct pbl_canopen *co, const uint8_t *hdr, size_t hdr_len,
                         const uint8_t *data, size_t len) {
  uint8_t *msg = co->ecat.msg;
  size_t sdo_len = PBL_MAX(hdr_len + len, 8U);

  /* An abort is a request of its own, whoever sends it */
  prv_coe_hdr(msg, hdr[0] == SDO_ABORT ? COE_SDO_REQ : COE_SDO_RESP);
  memset(&msg[COE_HDR_LEN], 0, sdo_len);
  memcpy(&msg[COE_HDR_LEN], hdr, hdr_len);
  if (len > 0U) {
    memcpy(&msg[COE_HDR_LEN + hdr_len], data, len);
  }
  prv_send(co, COE_HDR_LEN + sdo_len);
}

static void prv_emcy_send(struct pbl_canopen *co, const struct pbl_canopen__emcy *emcy) {
  uint8_t *msg = co->ecat.msg;

  prv_coe_hdr(msg, COE_EMCY);
  pbl_put_le16(emcy->code, &msg[2]);
  msg[4] = emcy->reg;
  memcpy(&msg[5], emcy->msef, sizeof(emcy->msef));
  prv_send(co, COE_HDR_LEN + 8U);
}

static void prv_sdo_abort(struct pbl_canopen *co, const uint8_t *req, uint32_t code) {
  uint8_t data[8] = {SDO_ABORT, req[1], req[2], req[3]};

  pbl_put_le32(code, &data[4]);
  prv_sdo_send(co, data, sizeof(data), nullptr, 0U);
}

static void prv_sdo_info_error(struct pbl_canopen *co) {
  uint8_t *msg = co->ecat.msg;

  prv_coe_hdr(msg, COE_SDO_INFO);
  msg[2] = SDO_INFO_ERROR;
  msg[3] = 0U;
  pbl_put_le16(0U, &msg[4]);
  pbl_put_le32(PBL_CANOPEN__ABORT_UNSUPPORTED, &msg[6]);
  prv_send(co, COE_HDR_LEN + 8U);
}

static void prv_receive(struct pbl_ethercat *ec, const uint8_t *data, size_t len, void *arg) {
  struct pbl_canopen *co = arg;
  uint8_t service;

  if (len < COE_HDR_LEN) {
    return;
  }
  service = (uint8_t)(pbl_get_le16(data) >> 12);

  (void)pbl_mutex_lock(&co->lock, PBL_FOREVER);
  if (!co->started) {
    pbl_mutex_unlock(&co->lock);
    return;
  }

  if (service == COE_SDO_REQ && len >= COE_HDR_LEN + 8U) {
    const uint8_t *req = &data[COE_HDR_LEN];
    uint8_t ccs = req[0] >> 5;

    if ((ccs == SDO_CCS_DOWNLOAD_INIT || ccs == SDO_CCS_UPLOAD_INIT) &&
        (req[0] & SDO_COMPLETE_ACCESS) != 0U) {
      prv_sdo_abort(co, req, PBL_CANOPEN__ABORT_UNSUPPORTED);
    } else {
      pbl_canopen__sdo_receive(co, req, len - COE_HDR_LEN);
    }
  } else if (service == COE_SDO_INFO) {
    prv_sdo_info_error(co);
  }
  pbl_mutex_unlock(&co->lock);
}

/* Process data */

/* Resolve the PDOs assigned in @p assign into @p map and @p map_len. */
static uint16_t prv_assign(struct pbl_canopen *co, uint16_t assign, bool tx,
                           const struct pbl_canopen_od_entry **map, uint8_t *map_len, uint8_t *num,
                           size_t *len) {
  const struct pbl_canopen_od *od = co->cfg.od;
  uint8_t count = (uint8_t)pbl_canopen__od_get_u32(od, assign, 0U);
  uint16_t code =
      tx ? PBL_ETHERCAT_AL_INVALID_INPUT_MAPPING : PBL_ETHERCAT_AL_INVALID_OUTPUT_MAPPING;

  *num = 0U;
  *len = 0U;

  for (uint8_t i = 1U; i <= count; i++) {
    uint16_t pdo = (uint16_t)pbl_canopen__od_get_u32(od, assign, i);
    uint8_t entries = (uint8_t)pbl_canopen__od_get_u32(od, pdo, 0U);
    size_t pdo_len;

    if (*num + entries > CONFIG_CANOPEN_ETHERCAT_PDO_ENTRIES ||
        pbl_canopen__pdo_map(co, pdo, tx, entries, CONFIG_ETHERCAT_PD_SIZE_MAX - *len, &map[*num],
                             &map_len[*num], &pdo_len) != 0U) {
      return code;
    }
    *num += entries;
    *len += pdo_len;
  }

  return PBL_ETHERCAT_AL_NO_ERROR;
}

static uint16_t prv_pd_config(struct pbl_canopen *co) {
  struct pbl_canopen__ethercat *c = &co->ecat;
  size_t out_len;
  size_t in_len;
  uint16_t code;

  code = prv_assign(co, IDX_RX_ASSIGN, false, c->rx_map, c->rx_len, &c->num_rx, &out_len);
  if (code != PBL_ETHERCAT_AL_NO_ERROR) {
    return code;
  }
  code = prv_assign(co, IDX_TX_ASSIGN, true, c->tx_map, c->tx_len, &c->num_tx, &in_len);
  if (code != PBL_ETHERCAT_AL_NO_ERROR) {
    return code;
  }

  return pbl_ethercat_set_pd_size(&c->ec, out_len, in_len) == 0
             ? PBL_ETHERCAT_AL_NO_ERROR
             : PBL_ETHERCAT_AL_INCONSISTENT_SETTINGS;
}

static enum pbl_canopen_nmt_state prv_nmt_of(uint8_t state) {
  switch (state) {
    case PBL_ESC_AL_STATE_OP:
      return PBL_CANOPEN_NMT_OPERATIONAL;
    case PBL_ESC_AL_STATE_PREOP:
    case PBL_ESC_AL_STATE_SAFEOP:
      return PBL_CANOPEN_NMT_PRE_OPERATIONAL;
    default:
      return PBL_CANOPEN_NMT_STOPPED;
  }
}

static uint16_t prv_state(struct pbl_ethercat *ec, uint8_t from, uint8_t to, void *arg) {
  struct pbl_canopen *co = arg;
  uint16_t code = PBL_ETHERCAT_AL_NO_ERROR;

  (void)pbl_mutex_lock(&co->lock, PBL_FOREVER);
  if (co->started) {
    if (from == PBL_ESC_AL_STATE_PREOP && to == PBL_ESC_AL_STATE_SAFEOP) {
      code = prv_pd_config(co);
    }
    if (code == PBL_ETHERCAT_AL_NO_ERROR) {
      pbl_canopen__set_nmt(co, prv_nmt_of(to));
    }
  }
  pbl_mutex_unlock(&co->lock);

  return code;
}

static void prv_outputs(struct pbl_ethercat *ec, const uint8_t *data, size_t len, void *arg) {
  struct pbl_canopen *co = arg;
  struct pbl_canopen__ethercat *c = &co->ecat;
  size_t off = 0U;

  (void)pbl_mutex_lock(&co->lock, PBL_FOREVER);
  for (uint8_t i = 0U; i < c->num_rx && co->started; i++) {
    if (c->rx_map[i] != nullptr) {
      (void)pbl_canopen__od_write_bus(co, c->rx_map[i], &data[off], c->rx_len[i]);
    }
    off += c->rx_len[i];
  }
  pbl_mutex_unlock(&co->lock);
}

static void prv_inputs(struct pbl_ethercat *ec, uint8_t *data, size_t len, void *arg) {
  struct pbl_canopen *co = arg;
  struct pbl_canopen__ethercat *c = &co->ecat;
  const struct pbl_canopen_callbacks *cb = co->cfg.cb;
  size_t off = 0U;

  (void)pbl_mutex_lock(&co->lock, PBL_FOREVER);
  if (co->started) {
    if (cb != nullptr && cb->sync != nullptr) {
      cb->sync(co, 0U, pbl_cycle_get_32(), co->cfg.arg);
    }
    for (uint8_t i = 0U; i < c->num_tx; i++) {
      pbl_canopen__od_to_wire(c->tx_map[i], &data[off], c->tx_len[i]);
      off += c->tx_len[i];
    }
  }
  pbl_mutex_unlock(&co->lock);
}

static const struct pbl_ethercat_callbacks s_ec_cb = {
  .state = prv_state,
  .outputs = prv_outputs,
  .inputs = prv_inputs,
};

/* Transport */

static int prv_start(struct pbl_canopen *co) {
  return pbl_ethercat_start(&co->ecat.ec);
}

static int prv_stop(struct pbl_canopen *co) {
  return pbl_ethercat_stop(&co->ecat.ec);
}

static void prv_reset_begin(struct pbl_canopen *co) {
}

static void prv_reset_end(struct pbl_canopen *co) {
  pbl_canopen__set_nmt(co, prv_nmt_of(pbl_ethercat_state(&co->ecat.ec)));
}

static void prv_nmt(struct pbl_canopen *co, enum pbl_canopen_nmt_state old) {
}

static uint32_t prv_check_sync_type(struct pbl_canopen *co, uint16_t index, uint32_t val) {
  uint32_t supported = pbl_canopen__od_get_u32(co->cfg.od, index, SUB_SYNC_SUPPORTED);

  if (val == SYNC_FREE_RUN || val == SYNC_SM ||
      (val == SYNC_DC_SYNC0 && (supported & SYNC_SUPPORTED_DC) != 0U)) {
    return 0U;
  }

  return PBL_CANOPEN__ABORT_VALUE;
}

static uint32_t prv_check(struct pbl_canopen *co, const struct pbl_canopen_od_entry *e,
                          uint32_t val) {
  const struct pbl_canopen_od *od = co->cfg.od;
  bool assign = e->index == IDX_RX_ASSIGN || e->index == IDX_TX_ASSIGN;
  size_t len;

  if ((e->index == IDX_SM_OUT || e->index == IDX_SM_IN) && e->subindex == SUB_SYNC_TYPE) {
    return prv_check_sync_type(co, e->index, val);
  }
  if (!assign && !prv_mapping(e->index)) {
    return 0U;
  }
  /* The process data is laid out on entering SafeOp. */
  if (pbl_ethercat_state(&co->ecat.ec) >= PBL_ESC_AL_STATE_SAFEOP) {
    return PBL_CANOPEN__ABORT_DATA_STATE;
  }
  if (e->subindex != 0U && pbl_canopen__od_get_u32(od, e->index, 0U) != 0U) {
    return PBL_CANOPEN__ABORT_DATA_STATE;
  }

  if (assign) {
    uint16_t base =
        e->index == IDX_RX_ASSIGN ? PBL_CANOPEN__IDX_RPDO_MAP : PBL_CANOPEN__IDX_TPDO_MAP;

    if (e->subindex == 0U) {
      return pbl_canopen__od_find(od, e->index, (uint8_t)val) != nullptr || val == 0U
                 ? 0U
                 : PBL_CANOPEN__ABORT_VALUE;
    }
    return val >= base && val < base + 0x200U && pbl_canopen__od_has_index(od, (uint16_t)val)
               ? 0U
               : PBL_CANOPEN__ABORT_VALUE;
  }

  if (e->subindex != 0U) {
    return 0U;
  }
  if (val > CONFIG_CANOPEN_ETHERCAT_PDO_ENTRIES ||
      pbl_canopen__od_find(od, e->index, (uint8_t)val) == nullptr) {
    return val == 0U ? 0U : PBL_CANOPEN__ABORT_VALUE;
  }

  return pbl_canopen__pdo_map(co, e->index, e->index >= PBL_CANOPEN__IDX_TPDO_MAP, (uint8_t)val,
                              CONFIG_ETHERCAT_PD_SIZE_MAX, nullptr, nullptr, &len);
}

static void prv_written(struct pbl_canopen *co, const struct pbl_canopen_od_entry *e) {
}

static void prv_changed(struct pbl_canopen *co, const struct pbl_canopen_od_entry *e) {
}

const struct pbl_canopen__transport pbl_canopen__ethercat = {
  .start = prv_start,
  .stop = prv_stop,
  .reset_begin = prv_reset_begin,
  .reset_end = prv_reset_end,
  .nmt = prv_nmt,
  .sdo_send = prv_sdo_send,
  .emcy_send = prv_emcy_send,
  .check = prv_check,
  .written = prv_written,
  .changed = prv_changed,
};

int pbl_canopen__ethercat_init(struct pbl_canopen *co) {
  const struct pbl_ethercat_config cfg = {
    .esc = co->cfg.esc,
    .dev = co->cfg.od->ethercat,
    .cb = &s_ec_cb,
    .arg = co,
  };
  struct pbl_canopen__ethercat *c = &co->ecat;
  int ret;

  ret = pbl_ethercat_init(&c->ec, &cfg);
  if (ret != 0) {
    return ret;
  }

  c->coe = (struct pbl_ethercat_mbx_handler){
    .type = PBL_ETHERCAT_MBX_COE,
    .receive = prv_receive,
    .arg = co,
  };
  ret = pbl_ethercat_mbx_register(&c->ec, &c->coe);
  if (ret != 0) {
    return ret;
  }

  co->sdo.max = pbl_ethercat_mbx_max(&c->ec) - COE_HDR_LEN;

  return 0;
}
