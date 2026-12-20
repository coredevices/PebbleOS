/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "socketcan_bottom.h"

#include <errno.h>
#include <string.h>

#include <pbl/drivers/can/socketcan.h>
#include <pbl/kernel/irq.h>
#include <pbl/util/bits.h>

#include <pbl_arch_posix.h>

#define NUM_FILTERS 16U
#define TX_SLOTS    8U
// A clock the bit timing of any rate divides
#define CORE_CLOCK 80000000U

static_assert(SOCKETCAN_FRAME_IDE == PBL_CAN_FRAME_IDE);
static_assert(SOCKETCAN_FRAME_RTR == PBL_CAN_FRAME_RTR);
static_assert(SOCKETCAN_FRAME_FDF == PBL_CAN_FRAME_FDF);
static_assert(SOCKETCAN_FRAME_BRS == PBL_CAN_FRAME_BRS);
static_assert(SOCKETCAN_FRAME_ESI == PBL_CAN_FRAME_ESI);
static_assert(SOCKETCAN_MAX_LEN == PBL_CAN_FD_MAX_LEN);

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
  uint32_t mode;
  bool started;
  // Frames written, to complete from the interrupt
  struct {
    pbl_can_tx_callback_t cb;
    void *arg;
  } pending[TX_SLOTS];
  uint32_t head;
  uint32_t count;
} s_can;

// Every frame without filters, or those some filter matches
static bool prv_accepted(const struct socketcan_frame *f) {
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

static void prv_isr(void *arg) {
  struct socketcan_frame f;

  while (s_can.count > 0U) {
    pbl_can_tx_callback_t cb = s_can.pending[s_can.head].cb;
    void *cb_arg = s_can.pending[s_can.head].arg;

    s_can.head = (s_can.head + 1U) % TX_SLOTS;
    s_can.count--;
    pbl_can_tx_done(&pbl_can_socketcan, cb, cb_arg, 0);
  }

  while (socketcan_bottom_recv(&f) > 0) {
    struct pbl_can_frame frame = {.id = f.id, .flags = f.flags, .len = f.len};

    if (!s_can.started || !prv_accepted(&f)) {
      continue;
    }
    memcpy(frame.data, f.data, f.len);
    pbl_can_receive(&pbl_can_socketcan, &frame);
  }
}

void socketcan_ready(void) {
  pbl_posix_irq_run(prv_isr, nullptr);
}

static int prv_init(const struct pbl_can *can) {
  return socketcan_bottom_attached() ? 0 : -ENODEV;
}

static int prv_get_core_clock(const struct pbl_can *can, uint32_t *rate) {
  *rate = CORE_CLOCK;
  return 0;
}

static int prv_configure(const struct pbl_can *can, const struct pbl_can_timing *nominal,
                         const struct pbl_can_timing *data, uint32_t mode) {
  s_can.mode = mode;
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

static int prv_start(const struct pbl_can *can) {
  if (socketcan_bottom_setup((s_can.mode & PBL_CAN_MODE_FD) != 0U) != 0) {
    return -EIO;
  }

  socketcan_bottom_flush();
  s_can.started = true;

  return 0;
}

static void prv_stop(const struct pbl_can *can) {
  s_can.started = false;

  while (s_can.count > 0U) {
    pbl_can_tx_callback_t cb = s_can.pending[s_can.head].cb;
    void *cb_arg = s_can.pending[s_can.head].arg;

    s_can.head = (s_can.head + 1U) % TX_SLOTS;
    s_can.count--;
    pbl_can_tx_done(can, cb, cb_arg, -ENETDOWN);
  }
}

static int prv_send(const struct pbl_can *can, const struct pbl_can_frame *frame,
                    pbl_can_tx_callback_t cb, void *arg) {
  struct socketcan_frame f = {.id = frame->id, .flags = frame->flags, .len = frame->len};

  if (s_can.count >= TX_SLOTS) {
    return -EBUSY;
  }

  memcpy(f.data, frame->data, frame->len);
  // Loopback stays off the interface, as on a controller
  if ((s_can.mode & PBL_CAN_MODE_LOOPBACK) != 0U) {
    if (socketcan_bottom_loop(&f) != 0) {
      return -EBUSY;
    }
  } else if (socketcan_bottom_send(&f) != 0) {
    return -EIO;
  }

  s_can.pending[(s_can.head + s_can.count) % TX_SLOTS].cb = cb;
  s_can.pending[(s_can.head + s_can.count) % TX_SLOTS].arg = arg;
  s_can.count++;
  socketcan_bottom_kick();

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

PBL_CAN_STATE_DEFINE(pbl_can_socketcan, TX_SLOTS);
const struct pbl_can pbl_can_socketcan =
    PBL_CAN_INIT(pbl_can_socketcan, "socketcan", nullptr, &s_ops, &s_limits, &s_limits,
                 PBL_CAN_MODE_LOOPBACK | PBL_CAN_MODE_LISTEN_ONLY | PBL_CAN_MODE_FD |
                     PBL_CAN_MODE_ONE_SHOT | PBL_CAN_MODE_MANUAL_RECOVERY,
                 NUM_FILTERS);
PBL_DEVICE_REGISTER(pbl_can_socketcan, &pbl_can_socketcan.dev);
