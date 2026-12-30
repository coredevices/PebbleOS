/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/i2c/stm32f4.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/idle.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/mmio.h>
#include <pbl/util/bits.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>
#include <pbl/util/units.h>

#if defined(CONFIG_DT_HAS_ST_STM32F4_I2C_ENABLED)
#include <pbl/soc/st/idle.h>

#include <hardware/stm32f4_i2c.h>

#define FREQ_MAX_MHZ 50U

// The controller clock stops in Stop mode
#define IDLE_BLOCK()   pbl_idle_state_block(SOC_STM32_IDLE_STOP)
#define IDLE_RELEASE() pbl_idle_state_release(SOC_STM32_IDLE_STOP)
#elif defined(CONFIG_DT_HAS_GD_GD32E507_I2C_ENABLED)
#include <hardware/gd32_i2c.h>

#define STM32F4_I2C_CR1_OFFSET   GD32_I2C_CTL0_OFFSET
#define STM32F4_I2C_CR2_OFFSET   GD32_I2C_CTL1_OFFSET
#define STM32F4_I2C_DR_OFFSET    GD32_I2C_DATA_OFFSET
#define STM32F4_I2C_SR1_OFFSET   GD32_I2C_STAT0_OFFSET
#define STM32F4_I2C_SR2_OFFSET   GD32_I2C_STAT1_OFFSET
#define STM32F4_I2C_CCR_OFFSET   GD32_I2C_CKCFG_OFFSET
#define STM32F4_I2C_TRISE_OFFSET GD32_I2C_RT_OFFSET

#define I2C_CR1_PE    I2C_CTL0_I2CEN
#define I2C_CR1_START I2C_CTL0_START
#define I2C_CR1_STOP  I2C_CTL0_STOP
#define I2C_CR1_ACK   I2C_CTL0_ACKEN
#define I2C_CR1_POS   I2C_CTL0_POAP
#define I2C_CR1_SWRST I2C_CTL0_SRESET

#define I2C_CR2_FREQ_MASK I2C_CTL1_I2CCLK_MASK
#define I2C_CR2_ITERREN   I2C_CTL1_ERRIE
#define I2C_CR2_ITEVTEN   I2C_CTL1_EVIE
#define I2C_CR2_ITBUFEN   I2C_CTL1_BUFIE

#define I2C_SR1_SB   I2C_STAT0_SBSEND
#define I2C_SR1_ADDR I2C_STAT0_ADDSEND
#define I2C_SR1_BTF  I2C_STAT0_BTC
#define I2C_SR1_RXNE I2C_STAT0_RBNE
#define I2C_SR1_TXE  I2C_STAT0_TBE
#define I2C_SR1_BERR I2C_STAT0_BERR
#define I2C_SR1_ARLO I2C_STAT0_LOSTARB
#define I2C_SR1_AF   I2C_STAT0_AERR
#define I2C_SR1_OVR  I2C_STAT0_OUERR

#define I2C_SR2_BUSY I2C_STAT1_I2CBSY

#define I2C_CCR_CCR_MASK I2C_CKCFG_CLKC_MASK
#define I2C_CCR_FS       I2C_CKCFG_FAST

#define FREQ_MAX_MHZ 127U

#define IDLE_BLOCK()
#define IDLE_RELEASE()
#endif

#define CR2_IRQS   (I2C_CR2_ITERREN | I2C_CR2_ITEVTEN | I2C_CR2_ITBUFEN)
#define SR1_ERRORS (I2C_SR1_BERR | I2C_SR1_ARLO | I2C_SR1_AF | I2C_SR1_OVR)

// Lowest bus clock, in MHz, and the lowest for fast mode
#define FREQ_MIN_MHZ    2U
#define FREQ_FM_MIN_MHZ 4U

// Shortest SCL settings of standard and fast mode
#define CCR_SM_MIN 4U
#define CCR_FM_MIN 1U

// A STOP takes a few bus clock periods
#define STOP_TIMEOUT_US 100U

// Clocks that take a device through the rest of a byte and its acknowledge, at 100 kHz
#define RECOVER_CLOCKS  9U
#define RECOVER_HALF_US 5U

static const struct pbl_i2c_stm32f4 *prv_i2c(const struct pbl_i2c_bus *bus) {
  return PBL_CONTAINER_OF(bus, const struct pbl_i2c_stm32f4, bus);
}

static inline uint32_t prv_getreg(const struct pbl_i2c_stm32f4 *i2c, uint32_t offset) {
  return pbl_readl(i2c->base + offset);
}

static inline void prv_putreg(const struct pbl_i2c_stm32f4 *i2c, uint32_t offset, uint32_t value) {
  pbl_writel(value, i2c->base + offset);
}

static inline void prv_modify(const struct pbl_i2c_stm32f4 *i2c, uint32_t offset, uint32_t clear,
                              uint32_t set) {
  pbl_modifyl(clear, set, i2c->base + offset);
}

static void prv_setup(const struct pbl_i2c_stm32f4 *i2c) {
  const struct pbl_i2c_stm32f4_state *st = i2c->state;

  prv_putreg(i2c, STM32F4_I2C_CR1_OFFSET, 0U);
  prv_putreg(i2c, STM32F4_I2C_CR2_OFFSET, st->cr2);
  prv_putreg(i2c, STM32F4_I2C_CCR_OFFSET, st->ccr);
  prv_putreg(i2c, STM32F4_I2C_TRISE_OFFSET, st->trise);
  prv_putreg(i2c, STM32F4_I2C_CR1_OFFSET, I2C_CR1_PE);
}

// A bus error leaves the controller to be reset, and set up again
static void prv_reset(const struct pbl_i2c_stm32f4 *i2c) {
  prv_putreg(i2c, STM32F4_I2C_CR1_OFFSET, I2C_CR1_SWRST);
  prv_putreg(i2c, STM32F4_I2C_CR1_OFFSET, 0U);
  prv_setup(i2c);
}

// A device left sending a byte holds SDA low: SCL clocks it through the byte, then a STOP frees
// the bus
static void prv_recover(const struct pbl_i2c_stm32f4 *i2c) {
  if (!pbl_gpio_is_connected(&i2c->scl) || !pbl_gpio_is_connected(&i2c->sda)) {
    return;
  }

  (void)pbl_gpio_configure(&i2c->sda, PBL_GPIO_INPUT);
  if (pbl_gpio_get(&i2c->sda) == 0) {
    (void)pbl_gpio_configure(&i2c->scl, PBL_GPIO_OUTPUT_HIGH);
    for (uint32_t i = 0U; i < RECOVER_CLOCKS && pbl_gpio_get(&i2c->sda) == 0; i++) {
      (void)pbl_gpio_set(&i2c->scl, false);
      pbl_busy_wait_us(RECOVER_HALF_US);
      (void)pbl_gpio_set(&i2c->scl, true);
      pbl_busy_wait_us(RECOVER_HALF_US);
    }

    (void)pbl_gpio_set(&i2c->scl, false);
    (void)pbl_gpio_configure(&i2c->sda, PBL_GPIO_OUTPUT_LOW);
    pbl_busy_wait_us(RECOVER_HALF_US);
    (void)pbl_gpio_set(&i2c->scl, true);
    pbl_busy_wait_us(RECOVER_HALF_US);
    (void)pbl_gpio_set(&i2c->sda, true);
    pbl_busy_wait_us(RECOVER_HALF_US);
  }

  (void)pbl_pinctrl_select_state(&i2c->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
}

// Messages joined by NOSTART go out as one segment, the others each after a repeated START
static void prv_segment(const struct pbl_i2c_stm32f4 *i2c) {
  struct pbl_i2c_stm32f4_state *st = i2c->state;
  uint32_t len = st->msgs[st->idx].len;
  uint8_t end = st->idx + 1U;

  while (end < st->num_msgs && (st->msgs[end].flags & PBL_I2C_MSG_NOSTART) != 0U) {
    len += st->msgs[end].len;
    end++;
  }

  st->seg_end = end;
  st->pos = 0U;
  st->left = len;
  st->moved = 0U;
  st->read = (st->msgs[st->idx].flags & PBL_I2C_MSG_READ) != 0U;
}

// The byte of the segment the transfer is at, past the messages it finished
static uint8_t *prv_byte(struct pbl_i2c_stm32f4_state *st) {
  while (st->pos >= st->msgs[st->idx].len) {
    st->idx++;
    st->pos = 0U;
  }

  st->left--;
  st->moved++;

  return &st->msgs[st->idx].buf[st->pos++];
}

static void prv_stop_allow(const struct pbl_i2c_stm32f4 *i2c) {
  struct pbl_i2c_stm32f4_state *st = i2c->state;
  bool blocked;

  pbl_irq_lock();
  blocked = st->stop_blocked;
  st->stop_blocked = false;
  pbl_irq_unlock();

  if (blocked) {
    IDLE_RELEASE();
  }
}

static void prv_complete(const struct pbl_i2c_stm32f4 *i2c, int status) {
  prv_modify(i2c, STM32F4_I2C_CR2_OFFSET, CR2_IRQS, 0U);
  prv_modify(i2c, STM32F4_I2C_CR1_OFFSET, I2C_CR1_ACK | I2C_CR1_POS, 0U);
  prv_stop_allow(i2c);
  pbl_i2c_bus_complete(&i2c->bus, status);
}

// A repeated START for the next segment, or the STOP after the last
static void prv_end_condition(const struct pbl_i2c_stm32f4 *i2c) {
  const struct pbl_i2c_stm32f4_state *st = i2c->state;

  prv_modify(i2c, STM32F4_I2C_CR1_OFFSET, 0U,
             st->seg_end < st->num_msgs ? I2C_CR1_START : I2C_CR1_STOP);
}

// The segment is done: the next starts with the START already asked for
static void prv_segment_done(const struct pbl_i2c_stm32f4 *i2c) {
  struct pbl_i2c_stm32f4_state *st = i2c->state;

  st->idx = st->seg_end;
  if (st->idx == st->num_msgs) {
    prv_complete(i2c, 0);
  }
}

// The GD32E507 clears ADDR only when nothing is written between the two reads
static void prv_addr_clear(const struct pbl_i2c_stm32f4 *i2c) {
  (void)prv_getreg(i2c, STM32F4_I2C_SR1_OFFSET);
  (void)prv_getreg(i2c, STM32F4_I2C_SR2_OFFSET);
}

// The address is acknowledged: the acknowledge of the last bytes and the end condition are set
// up before the controller receives them
static void prv_rx_addr(const struct pbl_i2c_stm32f4 *i2c) {
  const struct pbl_i2c_stm32f4_state *st = i2c->state;

  switch (st->left) {
    case 1U:
      prv_modify(i2c, STM32F4_I2C_CR1_OFFSET, I2C_CR1_ACK, 0U);
      prv_addr_clear(i2c);
      prv_end_condition(i2c);
      break;
    case 2U:
      prv_modify(i2c, STM32F4_I2C_CR1_OFFSET, I2C_CR1_ACK, I2C_CR1_POS);
      prv_addr_clear(i2c);
      break;
    default:
      prv_modify(i2c, STM32F4_I2C_CR1_OFFSET, 0U, I2C_CR1_ACK);
      prv_addr_clear(i2c);
      break;
  }
}

// The last three bytes wait for the byte transfer to finish, which holds the bus with the next
// byte in the shift register
static void prv_rx(const struct pbl_i2c_stm32f4 *i2c, uint32_t sr1) {
  struct pbl_i2c_stm32f4_state *st = i2c->state;

  if ((sr1 & I2C_SR1_BTF) != 0U && st->left == 3U) {
    prv_modify(i2c, STM32F4_I2C_CR1_OFFSET, I2C_CR1_ACK, 0U);
    *prv_byte(st) = (uint8_t)prv_getreg(i2c, STM32F4_I2C_DR_OFFSET);
    return;
  }

  if ((sr1 & I2C_SR1_BTF) != 0U && st->left == 2U) {
    prv_end_condition(i2c);
    *prv_byte(st) = (uint8_t)prv_getreg(i2c, STM32F4_I2C_DR_OFFSET);
    *prv_byte(st) = (uint8_t)prv_getreg(i2c, STM32F4_I2C_DR_OFFSET);
    prv_modify(i2c, STM32F4_I2C_CR1_OFFSET, I2C_CR1_POS, 0U);
    prv_segment_done(i2c);
    return;
  }

  if ((sr1 & I2C_SR1_RXNE) == 0U) {
    return;
  }

  if (st->left == 1U) {
    *prv_byte(st) = (uint8_t)prv_getreg(i2c, STM32F4_I2C_DR_OFFSET);
    prv_segment_done(i2c);
  } else if (st->left <= 3U) {
    prv_modify(i2c, STM32F4_I2C_CR2_OFFSET, I2C_CR2_ITBUFEN, 0U);
  } else {
    *prv_byte(st) = (uint8_t)prv_getreg(i2c, STM32F4_I2C_DR_OFFSET);
  }
}

// The last byte written, the byte transfer finished interrupt ends the segment
static void prv_tx(const struct pbl_i2c_stm32f4 *i2c, uint32_t sr1) {
  struct pbl_i2c_stm32f4_state *st = i2c->state;

  if ((sr1 & I2C_SR1_TXE) != 0U && st->left > 0U) {
    prv_putreg(i2c, STM32F4_I2C_DR_OFFSET, *prv_byte(st));
    if (st->left == 0U) {
      prv_modify(i2c, STM32F4_I2C_CR2_OFFSET, I2C_CR2_ITBUFEN, 0U);
    }
    return;
  }

  if ((sr1 & I2C_SR1_BTF) != 0U && st->left == 0U) {
    prv_end_condition(i2c);
    prv_segment_done(i2c);
  }
}

void pbl_i2c_stm32f4_irq_handler(const struct pbl_i2c_stm32f4 *i2c) {
  struct pbl_i2c_stm32f4_state *st = i2c->state;
  uint32_t sr1;

  if ((prv_getreg(i2c, STM32F4_I2C_CR2_OFFSET) & I2C_CR2_ITEVTEN) == 0U) {
    return;
  }

  sr1 = prv_getreg(i2c, STM32F4_I2C_SR1_OFFSET);

  // The controller holds the bus after a NACK until it sends the STOP
  if ((sr1 & I2C_SR1_AF) != 0U) {
    prv_putreg(i2c, STM32F4_I2C_SR1_OFFSET, ~I2C_SR1_AF & 0xffffU);
    prv_modify(i2c, STM32F4_I2C_CR1_OFFSET, 0U, I2C_CR1_STOP);
    prv_complete(i2c, st->moved == 0U ? -ENXIO : -EIO);
    return;
  }

  if ((sr1 & SR1_ERRORS) != 0U) {
    prv_putreg(i2c, STM32F4_I2C_SR1_OFFSET, ~SR1_ERRORS & 0xffffU);
    prv_reset(i2c);
    prv_complete(i2c, -EIO);
    return;
  }

  if ((sr1 & I2C_SR1_SB) != 0U) {
    prv_segment(i2c);
    // The GD32E507 clears SB only when nothing is written since the read of SR1
    prv_putreg(i2c, STM32F4_I2C_DR_OFFSET, ((uint32_t)st->addr << 1) | (st->read ? 1U : 0U));
    prv_modify(i2c, STM32F4_I2C_CR2_OFFSET, 0U, I2C_CR2_ITBUFEN);
    return;
  }

  if ((sr1 & I2C_SR1_ADDR) != 0U) {
    if (st->read) {
      prv_rx_addr(i2c);
      return;
    }

    prv_addr_clear(i2c);
    // An empty write ends at its address
    if (st->left == 0U) {
      prv_end_condition(i2c);
      prv_segment_done(i2c);
    }
    return;
  }

  if (st->read) {
    prv_rx(i2c, sr1);
  } else {
    prv_tx(i2c, sr1);
  }
}

static int prv_start(const struct pbl_i2c_bus *bus, uint16_t addr, struct pbl_i2c_msg *msgs,
                     uint8_t num_msgs) {
  const struct pbl_i2c_stm32f4 *i2c = prv_i2c(bus);
  struct pbl_i2c_stm32f4_state *st = i2c->state;
  int ret;

  ret = PBL_POLL_BUSY_US((prv_getreg(i2c, STM32F4_I2C_CR1_OFFSET) & I2C_CR1_STOP) == 0U, 1U,
                         STOP_TIMEOUT_US);
  if (ret != 0 || (prv_getreg(i2c, STM32F4_I2C_SR2_OFFSET) & I2C_SR2_BUSY) != 0U) {
    prv_reset(i2c);
  }

  st->msgs = msgs;
  st->num_msgs = num_msgs;
  st->idx = 0U;
  st->moved = 0U;
  st->addr = addr;
  st->stop_blocked = true;
  IDLE_BLOCK();

  prv_modify(i2c, STM32F4_I2C_CR2_OFFSET, 0U, CR2_IRQS);
  prv_modify(i2c, STM32F4_I2C_CR1_OFFSET, I2C_CR1_ACK | I2C_CR1_POS, I2C_CR1_START);

  return 0;
}

static void prv_abort(const struct pbl_i2c_bus *bus) {
  const struct pbl_i2c_stm32f4 *i2c = prv_i2c(bus);

  prv_modify(i2c, STM32F4_I2C_CR2_OFFSET, CR2_IRQS, 0U);
  prv_recover(i2c);
  prv_reset(i2c);
  prv_stop_allow(i2c);
}

static void prv_enable(const struct pbl_i2c_bus *bus) {
  const struct pbl_i2c_stm32f4 *i2c = prv_i2c(bus);

  (void)pbl_clk_enable(&i2c->clk);
  prv_setup(i2c);
}

static void prv_disable(const struct pbl_i2c_bus *bus) {
  const struct pbl_i2c_stm32f4 *i2c = prv_i2c(bus);

  prv_putreg(i2c, STM32F4_I2C_CR1_OFFSET, 0U);
  (void)pbl_clk_disable(&i2c->clk);
}

// SCL high and low for half the period in standard mode, a third and two thirds in fast mode
static int prv_timing(const struct pbl_i2c_stm32f4 *i2c, uint32_t pclk_hz) {
  struct pbl_i2c_stm32f4_state *st = i2c->state;
  const bool fast = i2c->clock_hz > 100000U;
  uint32_t freq_mhz = pclk_hz / 1000000U;
  uint32_t ccr;

  if (freq_mhz < (fast ? FREQ_FM_MIN_MHZ : FREQ_MIN_MHZ) || freq_mhz > FREQ_MAX_MHZ) {
    return -EINVAL;
  }

  if (fast) {
    ccr = PBL_MAX(PBL_DIV_ROUND_UP(pclk_hz, 3U * i2c->clock_hz), CCR_FM_MIN);
    st->ccr = I2C_CCR_FS | PBL_FIELD_PREP(I2C_CCR_CCR_MASK, ccr);
    st->trise = freq_mhz * 300U / 1000U + 1U;
  } else {
    ccr = PBL_MAX(PBL_DIV_ROUND_UP(pclk_hz, 2U * i2c->clock_hz), CCR_SM_MIN);
    st->ccr = PBL_FIELD_PREP(I2C_CCR_CCR_MASK, ccr);
    st->trise = freq_mhz + 1U;
  }

  if (ccr > PBL_FIELD_GET(I2C_CCR_CCR_MASK, I2C_CCR_CCR_MASK)) {
    return -EINVAL;
  }

  st->cr2 = PBL_FIELD_PREP(I2C_CR2_FREQ_MASK, freq_mhz);

  return 0;
}

static int prv_init(const struct pbl_i2c_bus *bus) {
  const struct pbl_i2c_stm32f4 *i2c = prv_i2c(bus);
  uint64_t rate_millihz;
  int ret;

  if (i2c->clock_hz == 0U || i2c->clock_hz > 400000U) {
    return -EINVAL;
  }

  ret = pbl_clk_get_rate(&i2c->clk, &rate_millihz);
  if (ret != 0) {
    return ret;
  }

  ret = prv_timing(i2c, (uint32_t)(rate_millihz / PBL_MILLIHZ_PER_HZ));
  if (ret != 0) {
    return ret;
  }

  ret = pbl_pinctrl_select_state(&i2c->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
  if (ret != 0) {
    return ret;
  }

  prv_recover(i2c);

  pbl_irq_enable(i2c->irq_ev);
  pbl_irq_enable(i2c->irq_er);

  return 0;
}

const struct pbl_i2c_bus_ops pbl_i2c_stm32f4_ops = {
  .init = prv_init,
  .enable = prv_enable,
  .disable = prv_disable,
  .start = prv_start,
  .abort = prv_abort,
};

#include PBL_DT_INSTANCES(gd_gd32e507_i2c)
#include PBL_DT_INSTANCES(st_stm32f4_i2c)
