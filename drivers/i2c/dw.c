/* SPDX-FileCopyrightText: 2026 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "dw_regs.h"

#include <errno.h>
#include <inttypes.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/i2c/dw.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/units.h>

PBL_LOG_MODULE_DECLARE(driver_i2c, CONFIG_DRIVER_I2C_LOG_LEVEL);

#define ENABLE_TIMEOUT_US 1000U
#define ABORT_TIMEOUT_US  1000U
#define MAX_BUS_HZ        1000000U
#define STD_BUS_HZ        100000U
#define FAST_BUS_HZ       400000U
#define SS_THIGH_NS       4000ULL
#define SS_TLOW_NS        4700ULL
#define FS_THIGH_NS       600ULL
#define FS_TLOW_NS        1300ULL
#define FSP_THIGH_NS      260ULL
#define FSP_TLOW_NS       500ULL
#define FALL_STD_FAST_NS  300ULL
#define FALL_FAST_PLUS_NS 120ULL
#define HOLD_STD_FAST_NS  300ULL
#define HOLD_FAST_PLUS_NS 120ULL
#define SPKLEN_NS         50ULL
#define MIN_SCL_HCNT      6U
#define MIN_SCL_LCNT      8U
#define MAX_7BIT_ADDR     0x7fU
#define TAR_INVALID       UINT16_MAX

#define INTR_ACTIVE \
  (DW_I2C_INTR_RX_FULL | DW_I2C_INTR_TX_EMPTY | DW_I2C_INTR_TX_ABRT | DW_I2C_INTR_STOP_DET)

static const struct pbl_i2c_dw *prv_i2c(const struct pbl_i2c_bus *bus) {
  return PBL_CONTAINER_OF(bus, const struct pbl_i2c_dw, bus);
}

static inline uint32_t prv_getreg(const struct pbl_i2c_dw *i2c, uint32_t offset) {
  return pbl_readl(i2c->base + offset);
}

static inline void prv_putreg(const struct pbl_i2c_dw *i2c, uint32_t offset, uint32_t value) {
  pbl_writel(value, i2c->base + offset);
}

static int prv_issue_abort(const struct pbl_i2c_dw *i2c) {
  prv_putreg(i2c, DW_I2C_IC_ENABLE_OFFSET, DW_I2C_ENABLE_EN | DW_I2C_ENABLE_ABORT);

  return PBL_POLL_BUSY_US((prv_getreg(i2c, DW_I2C_IC_ENABLE_OFFSET) & DW_I2C_ENABLE_ABORT) == 0U,
                          1U, ABORT_TIMEOUT_US);
}

static int prv_set_enabled(const struct pbl_i2c_dw *i2c, bool enable) {
  uint32_t target = enable ? DW_I2C_ENABLE_STATUS_IC_EN : 0U;
  int ret;

  if (!enable) {
    if ((prv_getreg(i2c, DW_I2C_IC_ENABLE_STATUS_OFFSET) & DW_I2C_ENABLE_STATUS_IC_EN) == 0U) {
      return 0;
    }

    if ((prv_getreg(i2c, DW_I2C_IC_STATUS_OFFSET) & DW_I2C_STATUS_MST_ON_HOLD_MASK) != 0U) {
      ret = prv_issue_abort(i2c);
      if (ret != 0) {
        return ret;
      }
    }

    ret = PBL_POLL_BUSY_US(
        (prv_getreg(i2c, DW_I2C_IC_STATUS_OFFSET) & DW_I2C_STATUS_MST_ACTIVITY) == 0U, 1U,
        ENABLE_TIMEOUT_US);
    if (ret != 0) {
      ret = prv_issue_abort(i2c);
      if (ret != 0) {
        return ret;
      }
      ret = PBL_POLL_BUSY_US(
          (prv_getreg(i2c, DW_I2C_IC_STATUS_OFFSET) & DW_I2C_STATUS_MST_ACTIVITY) == 0U, 1U,
          ENABLE_TIMEOUT_US);
      if (ret != 0) {
        return ret;
      }
    }
  }

  prv_putreg(i2c, DW_I2C_IC_ENABLE_OFFSET, enable ? DW_I2C_ENABLE_EN : 0U);

  return PBL_POLL_BUSY_US(
      (prv_getreg(i2c, DW_I2C_IC_ENABLE_STATUS_OFFSET) & DW_I2C_ENABLE_STATUS_IC_EN) == target, 1U,
      ENABLE_TIMEOUT_US);
}

static int prv_configure(const struct pbl_i2c_dw *i2c) {
  struct pbl_i2c_dw_state *state = i2c->state;
  uint32_t speed = (i2c->clock_hz <= STD_BUS_HZ) ? DW_I2C_CON_SPEED_STD : DW_I2C_CON_SPEED_FAST;
  uint32_t con = DW_I2C_CON_MASTER_MODE | DW_I2C_CON_SLAVE_DISABLE | DW_I2C_CON_RESTART_EN |
                 DW_I2C_CON_TX_EMPTY_CTRL | DW_I2C_CON_RX_FIFO_FULL_HLD_CTRL |
                 PBL_FIELD_PREP(DW_I2C_CON_SPEED_MASK, speed);
  int ret;

  prv_putreg(i2c, DW_I2C_IC_INTR_MASK_OFFSET, 0U);
  ret = prv_set_enabled(i2c, false);
  if (ret != 0) {
    return ret;
  }

  state->enabled = false;
  state->tar = TAR_INVALID;

  prv_putreg(i2c, DW_I2C_IC_CON_OFFSET, con);

  if (speed == DW_I2C_CON_SPEED_STD) {
    prv_putreg(i2c, DW_I2C_IC_SS_SCL_HCNT_OFFSET, state->hcnt);
    prv_putreg(i2c, DW_I2C_IC_SS_SCL_LCNT_OFFSET, state->lcnt);
  } else {
    prv_putreg(i2c, DW_I2C_IC_FS_SCL_HCNT_OFFSET, state->hcnt);
    prv_putreg(i2c, DW_I2C_IC_FS_SCL_LCNT_OFFSET, state->lcnt);
  }

  prv_putreg(i2c, DW_I2C_IC_FS_SPKLEN_OFFSET, state->spklen);
  prv_putreg(i2c, DW_I2C_IC_SDA_HOLD_OFFSET,
             PBL_FIELD_PREP(DW_I2C_SDA_HOLD_TX_MASK, state->sda_hold));
  prv_putreg(i2c, DW_I2C_IC_TX_TL_OFFSET, state->tx_fifo_depth / 2U);
  prv_putreg(i2c, DW_I2C_IC_RX_TL_OFFSET, 0U);
  (void)prv_getreg(i2c, DW_I2C_IC_CLR_INTR_OFFSET);

  return 0;
}

static void prv_rx_drain(const struct pbl_i2c_dw *i2c) {
  struct pbl_i2c_dw_state *state = i2c->state;

  while ((prv_getreg(i2c, DW_I2C_IC_STATUS_OFFSET) & DW_I2C_STATUS_RFNE) != 0U) {
    uint8_t data = (uint8_t)prv_getreg(i2c, DW_I2C_IC_DATA_CMD_OFFSET);

    while (state->rx_idx < state->num_msgs &&
           (state->msgs[state->rx_idx].flags & PBL_I2C_MSG_READ) == 0U) {
      state->rx_idx++;
      state->rx_pos = 0U;
    }

    if (state->rx_idx < state->num_msgs) {
      struct pbl_i2c_msg *msg = &state->msgs[state->rx_idx];

      msg->buf[state->rx_pos++] = data;
      if (state->rx_pos >= msg->len) {
        state->rx_idx++;
        state->rx_pos = 0U;
      }
    }

    if (state->rx_outstanding > 0U) {
      state->rx_outstanding--;
    }
  }
}

static void prv_tx_fill(const struct pbl_i2c_dw *i2c, bool *rx_stalled) {
  struct pbl_i2c_dw_state *state = i2c->state;

  *rx_stalled = false;

  while (state->tx_idx < state->num_msgs &&
         prv_getreg(i2c, DW_I2C_IC_TXFLR_OFFSET) < state->tx_fifo_depth) {
    const struct pbl_i2c_msg *msg = &state->msgs[state->tx_idx];
    bool read = (msg->flags & PBL_I2C_MSG_READ) != 0U;
    uint32_t cmd;

    if (read && state->rx_outstanding >= state->rx_fifo_depth) {
      *rx_stalled = true;
      break;
    }

    cmd = read ? DW_I2C_DATA_CMD_CMD : msg->buf[state->tx_pos];
    if (state->tx_pos == 0U && state->tx_idx > 0U && (msg->flags & PBL_I2C_MSG_NOSTART) == 0U) {
      cmd |= DW_I2C_DATA_CMD_RESTART;
    }

    state->tx_pos++;
    if (read) {
      state->rx_outstanding++;
    }

    if (state->tx_pos >= msg->len) {
      if (state->tx_idx + 1U == state->num_msgs) {
        cmd |= DW_I2C_DATA_CMD_STOP;
        state->tx_done = true;
      }
      state->tx_idx++;
      state->tx_pos = 0U;
    }

    prv_putreg(i2c, DW_I2C_IC_DATA_CMD_OFFSET, cmd);
  }
}

void pbl_i2c_dw_irq_handler(const struct pbl_i2c_dw *i2c) {
  struct pbl_i2c_dw_state *state = i2c->state;
  uint32_t stat = prv_getreg(i2c, DW_I2C_IC_INTR_STAT_OFFSET);

  if (stat == 0U) {
    return;
  }

  if ((stat & DW_I2C_INTR_TX_ABRT) != 0U) {
    // IC_TX_ABRT_SOURCE must be read before IC_CLR_TX_ABRT clears it
    uint32_t abrt = prv_getreg(i2c, DW_I2C_IC_TX_ABRT_SOURCE_OFFSET);
    int err;

    prv_putreg(i2c, DW_I2C_IC_INTR_MASK_OFFSET, 0U);
    (void)prv_getreg(i2c, DW_I2C_IC_CLR_TX_ABRT_OFFSET);
    (void)prv_getreg(i2c, DW_I2C_IC_CLR_INTR_OFFSET);

    if ((abrt & DW_I2C_TX_ABRT_ADDR_NOACK_MASK) != 0U) {
      err = -ENXIO;
    } else {
      PBL_LOG_DBG("tx abort 0x%08" PRIx32, abrt);
      err = ((abrt & DW_I2C_TX_ABRT_ARB_LOST) != 0U) ? -EAGAIN : -EIO;
    }

    pbl_i2c_bus_complete(&i2c->bus, err);
    return;
  }

  prv_rx_drain(i2c);

  if (!state->tx_done) {
    bool rx_stalled;
    uint32_t mask = INTR_ACTIVE;

    prv_tx_fill(i2c, &rx_stalled);
    if (state->tx_done || rx_stalled) {
      mask &= ~DW_I2C_INTR_TX_EMPTY;
    }
    prv_putreg(i2c, DW_I2C_IC_INTR_MASK_OFFSET, mask);
  }

  if ((stat & DW_I2C_INTR_STOP_DET) != 0U) {
    (void)prv_getreg(i2c, DW_I2C_IC_CLR_STOP_DET_OFFSET);
    state->stop_seen = true;
    prv_rx_drain(i2c);
  }

  if (state->stop_seen && state->tx_done && state->rx_outstanding == 0U) {
    prv_putreg(i2c, DW_I2C_IC_INTR_MASK_OFFSET, 0U);
    pbl_i2c_bus_complete(&i2c->bus, 0);
  }
}

static int prv_configure_timing(const struct pbl_i2c_dw *i2c, uint32_t clk_hz) {
  struct pbl_i2c_dw_state *state = i2c->state;
  uint64_t t_high;
  uint64_t t_low;
  uint64_t tf_ns;
  uint64_t hold_ns;
  uint64_t hcnt;
  uint64_t lcnt;
  uint64_t sda_hold;
  uint64_t spklen;

  if (i2c->clock_hz <= STD_BUS_HZ) {
    t_high = SS_THIGH_NS;
    t_low = SS_TLOW_NS;
    tf_ns = FALL_STD_FAST_NS;
    hold_ns = HOLD_STD_FAST_NS;
  } else if (i2c->clock_hz <= FAST_BUS_HZ) {
    t_high = FS_THIGH_NS;
    t_low = FS_TLOW_NS;
    tf_ns = FALL_STD_FAST_NS;
    hold_ns = HOLD_STD_FAST_NS;
  } else {
    t_high = FSP_THIGH_NS;
    t_low = FSP_TLOW_NS;
    tf_ns = FALL_FAST_PLUS_NS;
    hold_ns = HOLD_FAST_PLUS_NS;
  }

  if (i2c->scl_fall_ns != 0U) {
    tf_ns = i2c->scl_fall_ns;
  }
  if (i2c->sda_hold_ns != 0U) {
    hold_ns = i2c->sda_hold_ns;
  }

  hcnt = PBL_DIV_ROUND_CLOSEST((uint64_t)clk_hz * (t_high + tf_ns), PBL_NSEC_PER_SEC);
  lcnt = PBL_DIV_ROUND_CLOSEST((uint64_t)clk_hz * (t_low + tf_ns), PBL_NSEC_PER_SEC);
  if (hcnt < 3U + MIN_SCL_HCNT || lcnt < 1U + MIN_SCL_LCNT) {
    return -EINVAL;
  }

  hcnt -= 3U;
  lcnt -= 1U;
  sda_hold = PBL_DIV_ROUND_UP((uint64_t)clk_hz * hold_ns, PBL_NSEC_PER_SEC);
  if (hcnt > UINT16_MAX || lcnt > UINT16_MAX || sda_hold > lcnt - 2U) {
    return -EINVAL;
  }

  spklen = PBL_DIV_ROUND_UP((uint64_t)clk_hz * SPKLEN_NS, PBL_NSEC_PER_SEC);
  state->hcnt = (uint16_t)hcnt;
  state->lcnt = (uint16_t)lcnt;
  state->sda_hold = (uint16_t)sda_hold;
  state->spklen = (uint8_t)PBL_CLAMP(spklen, 1U, UINT8_MAX);

  return 0;
}

static int prv_init(const struct pbl_i2c_bus *bus) {
  const struct pbl_i2c_dw *i2c = prv_i2c(bus);
  struct pbl_i2c_dw_state *state = i2c->state;
  uint64_t rate_mhz;
  int ret;

  if (i2c->clock_hz != STD_BUS_HZ && i2c->clock_hz != FAST_BUS_HZ && i2c->clock_hz != MAX_BUS_HZ) {
    return -EINVAL;
  }

  ret = pbl_reset_reset(&i2c->rst);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_pinctrl_select_state(&i2c->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_get_rate(&i2c->clk, &rate_mhz);
  if (ret != 0) {
    return ret;
  }

  ret = prv_configure_timing(i2c, (uint32_t)(rate_mhz / PBL_MILLIHZ_PER_HZ));
  if (ret != 0) {
    return ret;
  }

  ret = pbl_clk_enable(&i2c->clk);
  if (ret != 0) {
    return ret;
  }

  if (i2c->fifo_depth != 0U) {
    state->rx_fifo_depth = i2c->fifo_depth;
    state->tx_fifo_depth = i2c->fifo_depth;
  } else {
    uint32_t comp = prv_getreg(i2c, DW_I2C_IC_COMP_PARAM_1_OFFSET);
    uint8_t rx_depth = (uint8_t)PBL_FIELD_GET(DW_I2C_COMP_PARAM_1_RX_DEPTH_MASK, comp);
    uint8_t tx_depth = (uint8_t)PBL_FIELD_GET(DW_I2C_COMP_PARAM_1_TX_DEPTH_MASK, comp);

    if (rx_depth == 0U || tx_depth == 0U) {
      (void)pbl_clk_disable(&i2c->clk);
      return -ENODEV;
    }

    state->rx_fifo_depth = rx_depth + 1U;
    state->tx_fifo_depth = tx_depth + 1U;
  }

  ret = prv_configure(i2c);
  (void)pbl_clk_disable(&i2c->clk);
  if (ret != 0) {
    return ret;
  }

  pbl_irq_enable(i2c->irq);

  return 0;
}

static void prv_enable(const struct pbl_i2c_bus *bus) {
  (void)pbl_clk_enable(&prv_i2c(bus)->clk);
}

static void prv_disable(const struct pbl_i2c_bus *bus) {
  const struct pbl_i2c_dw *i2c = prv_i2c(bus);

  prv_putreg(i2c, DW_I2C_IC_INTR_MASK_OFFSET, 0U);
  if (prv_set_enabled(i2c, false) == 0) {
    i2c->state->enabled = false;
  } else {
    PBL_LOG_WRN("Failed to disable controller");
  }
  (void)pbl_clk_disable(&i2c->clk);
}

static int prv_start(const struct pbl_i2c_bus *bus, uint16_t addr, struct pbl_i2c_msg *msgs,
                     uint8_t num_msgs) {
  const struct pbl_i2c_dw *i2c = prv_i2c(bus);
  struct pbl_i2c_dw_state *state = i2c->state;
  int ret;

  if (addr > MAX_7BIT_ADDR) {
    return -EINVAL;
  }

  for (uint8_t i = 0U; i < num_msgs; i++) {
    if (msgs[i].len == 0U) {
      return -ENOTSUP;
    }
  }

  prv_putreg(i2c, DW_I2C_IC_INTR_MASK_OFFSET, 0U);

  if (!state->enabled || state->tar != addr) {
    ret = prv_set_enabled(i2c, false);
    if (ret != 0) {
      return ret;
    }

    state->enabled = false;
    prv_putreg(i2c, DW_I2C_IC_TAR_OFFSET, addr);
    state->tar = addr;

    ret = prv_set_enabled(i2c, true);
    if (ret != 0) {
      return ret;
    }

    state->enabled = true;
  }

  (void)prv_getreg(i2c, DW_I2C_IC_CLR_INTR_OFFSET);

  state->msgs = msgs;
  state->num_msgs = num_msgs;
  state->tx_idx = 0U;
  state->tx_pos = 0U;
  state->rx_idx = 0U;
  state->rx_pos = 0U;
  state->rx_outstanding = 0U;
  state->tx_done = false;
  state->stop_seen = false;

  prv_putreg(i2c, DW_I2C_IC_INTR_MASK_OFFSET, INTR_ACTIVE);

  return 0;
}

static void prv_abort(const struct pbl_i2c_bus *bus) {
  const struct pbl_i2c_dw *i2c = prv_i2c(bus);

  prv_putreg(i2c, DW_I2C_IC_INTR_MASK_OFFSET, 0U);
  (void)prv_issue_abort(i2c);
  (void)prv_set_enabled(i2c, false);
  i2c->state->enabled = false;
  i2c->state->tar = TAR_INVALID;

  (void)pbl_reset_reset(&i2c->rst);
  (void)prv_configure(i2c);
  pbl_irq_clear_pending(i2c->irq);
}

const struct pbl_i2c_bus_ops pbl_i2c_dw_ops = {
  .init = prv_init,
  .enable = prv_enable,
  .disable = prv_disable,
  .start = prv_start,
  .abort = prv_abort,
};

#include PBL_DT_INSTANCES(snps_designware_i2c)
