/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>
#include <string.h>

#include <pbl/console/console.h>
#include <pbl/drivers/can/console.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/work.h>
#include <pbl/util/bits.h>
#include <pbl/util/byteorder.h>

#define CONSOLE_CHANNEL 'C'
#define NUM_FILTERS     16U
#define TX_SLOTS        16U
#define RECORD_HDR      6U
// A clock the bit timing of any rate divides
#define CORE_CLOCK 80000000U

static const struct pbl_can_timing_limits s_limits = {
  .tseg1_min = 2U,
  .tseg1_max = 256U,
  .tseg2_min = 1U,
  .tseg2_max = 128U,
  .sjw_max = 128U,
  .prescaler_min = 1U,
  .prescaler_max = 1024U,
};

static struct {
  struct pbl_can_filter filters[NUM_FILTERS];
  uint32_t enabled;
  bool started;
  // Frames to send, with what completes them
  struct {
    struct pbl_can_frame frame;
    pbl_can_tx_callback_t cb;
    void *arg;
  } queue[TX_SLOTS];
  uint32_t head;
  uint32_t count;
  uint8_t payload[PBL_CONSOLE_FRAME_MTU];
} s_can;

static void prv_flush(struct pbl_work *work);

static PBL_WORK_DEFINE(s_flush, prv_flush);

// Every frame without filters, or those some filter matches
static bool prv_accepted(const struct pbl_can_frame *f) {
  if (s_can.enabled == 0U) {
    return true;
  }

  for (uint32_t n = 0U; n < NUM_FILTERS; n++) {
    const struct pbl_can_filter *filter = &s_can.filters[n];

    if ((s_can.enabled & PBL_BIT(n)) != 0U &&
        ((filter->flags ^ f->flags) & PBL_CAN_FRAME_IDE) == 0U &&
        ((filter->id ^ f->id) & filter->mask) == 0U) {
      return true;
    }
  }

  return false;
}

// As many queued frames as fit in a console frame, then their completions
static void prv_flush(struct pbl_work *work) {
  for (;;) {
    uint32_t taken = 0U;
    size_t len = 0U;

    pbl_irq_lock();
    while (taken < s_can.count) {
      const struct pbl_can_frame *f = &s_can.queue[(s_can.head + taken) % TX_SLOTS].frame;

      if (len + RECORD_HDR + f->len > sizeof(s_can.payload)) {
        break;
      }
      s_can.payload[len] = f->flags;
      s_can.payload[len + 1U] = f->len;
      pbl_put_le32(f->id, &s_can.payload[len + 2U]);
      memcpy(&s_can.payload[len + RECORD_HDR], f->data, f->len);
      len += RECORD_HDR + f->len;
      taken++;
    }
    pbl_irq_unlock();

    if (taken == 0U) {
      return;
    }

    pbl_console_frame_send(CONSOLE_CHANNEL, 0U, s_can.payload, len);

    for (uint32_t n = 0U; n < taken; n++) {
      pbl_can_tx_callback_t cb;
      void *arg;

      pbl_irq_lock();
      cb = s_can.queue[s_can.head].cb;
      arg = s_can.queue[s_can.head].arg;
      s_can.head = (s_can.head + 1U) % TX_SLOTS;
      s_can.count--;
      pbl_irq_unlock();
      pbl_can_tx_done(&pbl_can_console, cb, arg, 0);
    }
  }
}

static void prv_receive(const void *payload, size_t len) {
  const uint8_t *p = payload;

  while (len >= RECORD_HDR) {
    struct pbl_can_frame frame = {.flags = p[0], .len = p[1], .id = pbl_get_le32(&p[2])};

    if (frame.len > PBL_CAN_FD_MAX_LEN || len < RECORD_HDR + frame.len) {
      return;
    }
    memcpy(frame.data, &p[RECORD_HDR], frame.len);
    p += RECORD_HDR + frame.len;
    len -= RECORD_HDR + frame.len;

    if (s_can.started && prv_accepted(&frame)) {
      pbl_can_receive(&pbl_can_console, &frame);
    }
  }
}

PBL_CONSOLE_CHANNEL_DEFINE(can, CONSOLE_CHANNEL, prv_receive, nullptr);

static int prv_init(const struct pbl_can *can) {
  return 0;
}

static int prv_get_core_clock(const struct pbl_can *can, uint32_t *rate) {
  *rate = CORE_CLOCK;
  return 0;
}

static int prv_configure(const struct pbl_can *can, const struct pbl_can_timing *nominal,
                         const struct pbl_can_timing *data, uint32_t mode) {
  return 0;
}

static int prv_set_filter(const struct pbl_can *can, uint8_t idx,
                          const struct pbl_can_filter *filter) {
  if (filter == nullptr) {
    s_can.enabled &= ~PBL_BIT(idx);
  } else {
    s_can.filters[idx] = *filter;
    s_can.enabled |= PBL_BIT(idx);
  }

  return 0;
}

// Listening to the console, which it does not by default
static int prv_start(const struct pbl_can *can) {
  s_can.started = true;
  pbl_console_set_rx_enabled(true);
  return 0;
}

static void prv_stop(const struct pbl_can *can) {
  s_can.started = false;
}

// Under the class's interrupt lock: queued, then sent from the system work queue
static int prv_send(const struct pbl_can *can, const struct pbl_can_frame *frame,
                    pbl_can_tx_callback_t cb, void *arg) {
  uint32_t slot;

  if (s_can.count >= TX_SLOTS) {
    return -EBUSY;
  }

  slot = (s_can.head + s_can.count) % TX_SLOTS;
  s_can.queue[slot].frame = *frame;
  s_can.queue[slot].cb = cb;
  s_can.queue[slot].arg = arg;
  s_can.count++;
  (void)pbl_work_submit(&pbl_sys_workq, &s_flush);

  return 0;
}

static void prv_abort(const struct pbl_can *can, pbl_can_tx_callback_t cb, void *arg) {
}

static int prv_get_state(const struct pbl_can *can, enum pbl_can_bus_state *state,
                         struct pbl_can_err_cnt *cnt) {
  *state = PBL_CAN_STATE_ERROR_ACTIVE;
  *cnt = (struct pbl_can_err_cnt){0};

  return 0;
}

static int prv_recover(const struct pbl_can *can) {
  return 0;
}

static const struct pbl_can_ops s_ops = {
  .init = prv_init,
  .get_core_clock = prv_get_core_clock,
  .configure = prv_configure,
  .set_filter = prv_set_filter,
  .start = prv_start,
  .stop = prv_stop,
  .send = prv_send,
  .abort = prv_abort,
  .get_state = prv_get_state,
  .recover = prv_recover,
};

PBL_CAN_STATE_DEFINE(pbl_can_console, TX_SLOTS);
const struct pbl_can pbl_can_console =
    PBL_CAN_INIT(pbl_can_console, "console-can", nullptr, &s_ops, &s_limits, &s_limits,
                 PBL_CAN_MODE_LISTEN_ONLY | PBL_CAN_MODE_FD | PBL_CAN_MODE_ONE_SHOT |
                     PBL_CAN_MODE_MANUAL_RECOVERY,
                 NUM_FILTERS);
PBL_DEVICE_REGISTER(pbl_can_console, &pbl_can_console.dev);
