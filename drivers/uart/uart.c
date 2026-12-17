/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/drivers/uart/driver.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/sched.h>
#include <pbl/util/math.h>
#include <pbl/util/misc.h>

// Most bytes queued with interrupts locked at a time; a write up to this long is queued whole
#define TX_CHUNK 128U

static_assert(CONFIG_UART_TX_BUF_SIZE > 0, "ports need a transmit buffer");

PBL_DEVICE_CLASS_DEFINE(pbl_uart_class, "uart");

static const struct pbl_uart *prv_uart(const struct pbl_device *dev) {
  return PBL_CONTAINER_OF(dev, const struct pbl_uart, dev);
}

int pbl_uart_dev_init(const struct pbl_device *dev) {
  const struct pbl_uart *uart = prv_uart(dev);
  struct pbl_uart_state *state = uart->state;
  int ret;

  ret = uart->ops->init(uart);
  if (ret != 0) {
    return ret;
  }

  if (!state->early) {
    state->cfg = (struct pbl_uart_config){.baudrate = uart->baudrate};
  }

  pbl_mutex_init(&state->tx_lock);
  pbl_sem_init(&state->tx_room, 0U, 1U);
  pbl_sem_init(&state->tx_drained, 0U, 1U);

  pbl_irq_lock();
  ret = uart->ops->configure(uart, &state->cfg);
  pbl_irq_unlock();

  return ret;
}

bool pbl_uart_receive(const struct pbl_uart *uart, uint8_t c) {
  struct pbl_uart_state *state = uart->state;

  if (!state->rx_enabled) {
    return false;
  }

  state->rx_cb(uart, c, state->rx_arg);

  return state->rx_enabled;
}

static bool prv_can_send(const struct pbl_uart *uart) {
  return uart->state->early || pbl_device_is_ready(&uart->dev);
}

// Once its device is ready, the port sends from its buffer
static bool prv_buffered(const struct pbl_uart *uart) {
  return pbl_device_is_ready(&uart->dev);
}

static bool prv_can_wait(void) {
  return !(pbl_in_isr() || pbl_irq_is_locked() || pbl_sched_is_locked() ||
           !pbl_kernel_is_running());
}

size_t pbl_uart_tx_claim(const struct pbl_uart *uart, const uint8_t **data) {
  struct pbl_uart_state *state = uart->state;

  *data = &uart->tx_buf[state->tx_tail];

  return PBL_MIN(state->tx_len, uart->tx_size - state->tx_tail);
}

void pbl_uart_tx_done(const struct pbl_uart *uart, size_t n) {
  struct pbl_uart_state *state = uart->state;

  state->tx_tail = (state->tx_tail + n) % uart->tx_size;
  state->tx_len -= n;

  // A writer waiting for room wakes once half the buffer is free
  if (state->tx_waiting && state->tx_len <= uart->tx_size / 2U) {
    state->tx_waiting = false;
    pbl_sem_give(&state->tx_room);
  }
}

void pbl_uart_tx_idle(const struct pbl_uart *uart) {
  struct pbl_uart_state *state = uart->state;

  if (state->tx_busy && state->tx_len == 0U) {
    state->tx_busy = false;
    pbl_sem_give(&state->tx_drained);
  }
}

void pbl_uart_tx_start_polled(const struct pbl_uart *uart) {
  const uint8_t *data;
  size_t n;

  while ((n = pbl_uart_tx_claim(uart, &data)) > 0U) {
    for (size_t i = 0U; i < n; i++) {
      uart->ops->poll_out(uart, data[i]);
    }
    pbl_uart_tx_done(uart, n);
  }

  pbl_uart_tx_idle(uart);
}

// Locked: stops the interrupt path, for polled output
static void prv_tx_stop(const struct pbl_uart *uart) {
  if (uart->ops->tx_stop != nullptr) {
    uart->ops->tx_stop(uart);
  }
}

// Locked, the interrupt path stopped: sends the oldest @p len queued bytes, polled
static void prv_tx_send_polled(const struct pbl_uart *uart, size_t len) {
  const uint8_t *data;
  size_t n;

  while (len > 0U && (n = PBL_MIN(pbl_uart_tx_claim(uart, &data), len)) > 0U) {
    for (size_t i = 0U; i < n; i++) {
      uart->ops->poll_out(uart, data[i]);
    }
    pbl_uart_tx_done(uart, n);
    len -= n;
  }
}

// Locked: sends the oldest queued bytes, polled, until @p len more fit
static void prv_tx_make_room(const struct pbl_uart *uart, size_t len) {
  struct pbl_uart_state *state = uart->state;

  if (uart->tx_size - state->tx_len >= len) {
    return;
  }

  prv_tx_stop(uart);
  if (uart->tx_size - state->tx_len < len) {
    prv_tx_send_polled(uart, len - (uart->tx_size - state->tx_len));
  }
}

// Locked: sends what is queued, polled, ahead of what follows
static void prv_tx_drain(const struct pbl_uart *uart) {
  struct pbl_uart_state *state = uart->state;

  if (state->tx_busy) {
    prv_tx_stop(uart);
  }

  prv_tx_send_polled(uart, state->tx_len);

  if (state->tx_busy) {
    state->tx_busy = false;
    pbl_sem_give(&state->tx_drained);
  }
}

// Locked: queues up to TX_CHUNK bytes, all of them or, without room, none
static size_t prv_tx_put(const struct pbl_uart *uart, const uint8_t *data, size_t len) {
  struct pbl_uart_state *state = uart->state;
  size_t head = (state->tx_tail + state->tx_len) % uart->tx_size;
  size_t n = PBL_MIN(len, TX_CHUNK);
  size_t first;

  if (n > uart->tx_size - state->tx_len) {
    if (n < uart->tx_size) {
      return 0U;
    }
    n = uart->tx_size - state->tx_len;
  }
  first = PBL_MIN(n, uart->tx_size - head);

  memcpy(&uart->tx_buf[head], data, first);
  memcpy(uart->tx_buf, &data[first], n - first);
  state->tx_len += n;

  return n;
}

int pbl_uart_early_init(const struct pbl_uart *uart, const struct pbl_uart_config *cfg) {
  int ret;

  if (cfg->baudrate == 0U) {
    return -EINVAL;
  }

  if (uart->ops->early_init == nullptr) {
    return -ENOTSUP;
  }

  ret = uart->ops->early_init(uart);
  if (ret != 0) {
    return ret;
  }

  pbl_irq_lock();
  ret = uart->ops->configure(uart, cfg);
  if (ret == 0) {
    uart->state->cfg = *cfg;
    uart->state->early = true;
  }
  pbl_irq_unlock();

  return ret;
}

int pbl_uart_configure(const struct pbl_uart *uart, const struct pbl_uart_config *cfg) {
  int ret;

  if (!pbl_device_is_ready(&uart->dev)) {
    return -ENODEV;
  }

  if (cfg->baudrate == 0U) {
    return -EINVAL;
  }

  pbl_irq_lock();
  prv_tx_drain(uart);
  ret = uart->ops->configure(uart, cfg);
  if (ret == 0) {
    uart->state->cfg = *cfg;
  }
  pbl_irq_unlock();

  return ret;
}

int pbl_uart_config_get(const struct pbl_uart *uart, struct pbl_uart_config *cfg) {
  if (!pbl_device_is_ready(&uart->dev)) {
    return -ENODEV;
  }

  *cfg = uart->state->cfg;

  return 0;
}

// Locked per byte, the interrupt path stopped if it was started meanwhile
static void prv_poll_out(const struct pbl_uart *uart, const uint8_t *data, size_t len) {
  for (size_t i = 0U; i < len; i++) {
    pbl_irq_lock();
    prv_tx_drain(uart);
    uart->ops->poll_out(uart, data[i]);
    pbl_irq_unlock();
  }
}

void pbl_uart_poll_out(const struct pbl_uart *uart, uint8_t c) {
  if (!prv_can_send(uart)) {
    return;
  }

  prv_poll_out(uart, &c, 1U);
}

void pbl_uart_flush(const struct pbl_uart *uart) {
  struct pbl_uart_state *state = uart->state;

  if (!prv_can_send(uart)) {
    return;
  }

  // A thread waits with interrupts enabled, also for what the port still holds
  if (prv_buffered(uart) && prv_can_wait()) {
    (void)pbl_mutex_lock(&state->tx_lock, PBL_FOREVER);
    for (;;) {
      bool busy;

      pbl_irq_lock();
      busy = state->tx_busy;
      pbl_irq_unlock();

      if (!busy) {
        break;
      }
      (void)pbl_sem_take(&state->tx_drained, PBL_FOREVER);
    }
    if (uart->ops->flush != nullptr) {
      uart->ops->flush(uart);
    }
    pbl_mutex_unlock(&state->tx_lock);

    return;
  }

  pbl_irq_lock();
  prv_tx_drain(uart);
  if (uart->ops->flush != nullptr) {
    uart->ops->flush(uart);
  }
  pbl_irq_unlock();
}

int pbl_uart_write(const struct pbl_uart *uart, const void *data, size_t len,
                   pbl_timeout_t timeout) {
  struct pbl_uart_state *state = uart->state;
  const uint8_t *bytes = data;
  size_t done = 0U;

  if (!prv_can_send(uart)) {
    return -ENODEV;
  }

  // An early console has no interrupt yet
  if (!prv_buffered(uart)) {
    prv_poll_out(uart, bytes, len);
    return (int)len;
  }

  // Where it cannot wait, a write is queued whole, after sending just enough to make room
  if (!prv_can_wait()) {
    pbl_irq_lock();
    if (len <= uart->tx_size) {
      prv_tx_make_room(uart, len);
      while (done < len) {
        done += prv_tx_put(uart, &bytes[done], len - done);
      }
      if (len > 0U) {
        state->tx_busy = true;
        uart->ops->tx_start(uart);
      }
    } else {
      prv_tx_drain(uart);
      for (; done < len; done++) {
        uart->ops->poll_out(uart, bytes[done]);
      }
    }
    pbl_irq_unlock();

    return (int)len;
  }

  // Threads write in turns, so only one of them waits for room
  if (pbl_mutex_lock(&state->tx_lock, timeout) != 0) {
    return -ETIMEDOUT;
  }

  while (done < len) {
    size_t n = 0U;

    pbl_irq_lock();
    n = prv_tx_put(uart, &bytes[done], len - done);
    if (n > 0U) {
      state->tx_busy = true;
      uart->ops->tx_start(uart);
    } else {
      state->tx_waiting = true;
    }
    pbl_irq_unlock();

    done += n;
    if (done < len && n == 0U && pbl_sem_take(&state->tx_room, timeout) != 0) {
      break;
    }
  }

  pbl_mutex_unlock(&state->tx_lock);

  return done > 0U || len == 0U ? (int)done : -ETIMEDOUT;
}

int pbl_uart_rx_enable(const struct pbl_uart *uart, pbl_uart_rx_callback_t cb, void *arg) {
  struct pbl_uart_state *state = uart->state;
  int ret = 0;

  if (!pbl_device_is_ready(&uart->dev)) {
    return -ENODEV;
  }

  pbl_irq_lock();
  state->rx_cb = cb;
  state->rx_arg = arg;
  if (!state->rx_enabled) {
    state->rx_enabled = true;
    ret = uart->ops->rx_enable(uart);
    if (ret != 0) {
      state->rx_enabled = false;
    }
  }
  pbl_irq_unlock();

  return ret;
}

int pbl_uart_rx_disable(const struct pbl_uart *uart) {
  struct pbl_uart_state *state = uart->state;

  if (!pbl_device_is_ready(&uart->dev)) {
    return -ENODEV;
  }

  pbl_irq_lock();
  if (state->rx_suspended) {
    (void)uart->ops->rx_resume(uart);
    state->rx_suspended = false;
  }
  if (state->rx_enabled) {
    uart->ops->rx_disable(uart);
    state->rx_enabled = false;
  }
  pbl_irq_unlock();

  return 0;
}

int pbl_uart_rx_suspend(const struct pbl_uart *uart, pbl_uart_wake_callback_t cb, void *arg) {
  struct pbl_uart_state *state = uart->state;
  int ret = 0;

  if (!pbl_device_is_ready(&uart->dev)) {
    return -ENODEV;
  }

  if (uart->ops->rx_suspend == nullptr) {
    return -ENOTSUP;
  }

  pbl_irq_lock();
  if (!state->rx_enabled || state->cfg.flow_ctrl != PBL_UART_FLOW_CTRL_RTS_CTS) {
    ret = -EINVAL;
  } else if (!state->rx_suspended) {
    state->wake_cb = cb;
    state->wake_arg = arg;
    ret = uart->ops->rx_suspend(uart);
    state->rx_suspended = ret == 0;
  }
  pbl_irq_unlock();

  return ret;
}

int pbl_uart_rx_resume(const struct pbl_uart *uart) {
  struct pbl_uart_state *state = uart->state;
  int ret = 0;

  if (!pbl_device_is_ready(&uart->dev)) {
    return -ENODEV;
  }

  pbl_irq_lock();
  if (state->rx_suspended) {
    ret = uart->ops->rx_resume(uart);
    state->rx_suspended = ret != 0;
  }
  pbl_irq_unlock();

  return ret;
}

void pbl_uart_wake(const struct pbl_uart *uart) {
  struct pbl_uart_state *state = uart->state;

  if (state->rx_suspended) {
    state->wake_cb(uart, state->wake_arg);
  }
}
