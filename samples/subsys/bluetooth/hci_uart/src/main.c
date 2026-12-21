/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>

#include <pbl/drivers/bt_hci.h>
#include <pbl/drivers/uart.h>
#include <pbl/kernel/sem.h>
#include <pbl/kernel/thread.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/ringbuf.h>

/* Room for a BR/EDR ACL packet of 1021 bytes, the largest a controller takes, and its header. */
#define PKT_MAX 1028U

/* From the host, what the UART receives; to the host, what the controller hands over. */
PBL_RINGBUF_DEFINE(s_h2c, 2048);
PBL_RINGBUF_DEFINE(s_c2h, 2048);

static PBL_SEM_DEFINE(s_h2c_ready, 0, 1);
static PBL_SEM_DEFINE(s_c2h_ready, 0, 1);

static atomic_bool s_c2h_stalled;
static atomic_uint s_h2c_lost;

static struct pbl_thread s_c2h_thread;
PBL_THREAD_STACK_DEFINE(s_c2h_stack, 1024);

static uint8_t s_pkt[PKT_MAX];

static void prv_uart_rx(const struct pbl_uart *uart, uint8_t c, void *arg) {
  if (pbl_ringbuf_put(&s_h2c, &c, 1U) == 0U) {
    atomic_fetch_add(&s_h2c_lost, 1U);
  }
  pbl_sem_give(&s_h2c_ready);
}

/* What does not fit stays in the driver until the ring has room again. */
static size_t prv_hci_rx(const struct pbl_bt_hci *hci, const uint8_t *data, size_t len, void *arg) {
  size_t taken = pbl_ringbuf_put(&s_c2h, data, len);

  if (taken < len) {
    atomic_store(&s_c2h_stalled, true);
  }
  pbl_sem_give(&s_c2h_ready);

  return taken;
}

/* The controller's H4 stream goes to the host as it is. */
static void prv_c2h_main(void *arg) {
  uint8_t buf[64];

  while (true) {
    size_t len = pbl_ringbuf_get(&s_c2h, buf, sizeof(buf));

    if (len == 0U) {
      if (atomic_exchange(&s_c2h_stalled, false)) {
        pbl_bt_hci_rx_resume(BT_HCI);
        continue;
      }
      (void)pbl_sem_take(&s_c2h_ready, PBL_FOREVER);
      continue;
    }

    (void)pbl_uart_write(BT_HCI_HOST_UART, buf, len, PBL_FOREVER);
  }
}

static void prv_read(uint8_t *data, size_t len) {
  while (len > 0U) {
    size_t got = pbl_ringbuf_get(&s_h2c, data, len);

    if (got == 0U) {
      (void)pbl_sem_take(&s_h2c_ready, PBL_FOREVER);
      continue;
    }
    data += got;
    len -= got;
  }
}

/* Length of the header of a packet the host sends, which gives the length of the rest. */
static size_t prv_hdr_len(uint8_t type) {
  switch (type) {
    case PBL_BT_HCI_H4_CMD:
    case PBL_BT_HCI_H4_SCO:
      return 3U;
    case PBL_BT_HCI_H4_ACL:
    case PBL_BT_HCI_H4_ISO:
      return 4U;
    default:
      return 0U;
  }
}

static size_t prv_payload_len(uint8_t type, const uint8_t *hdr) {
  switch (type) {
    case PBL_BT_HCI_H4_ACL:
      return pbl_get_le16(&hdr[2]);
    case PBL_BT_HCI_H4_ISO:
      return pbl_get_le16(&hdr[2]) & 0x3fffU;
    default:
      return hdr[2];
  }
}

/* The host's H4 stream is cut into packets, each handed to the controller whole. */
static void prv_h2c(void) {
  while (true) {
    uint8_t type;
    size_t hdr_len, len;
    int ret;

    prv_read(&type, 1U);
    hdr_len = prv_hdr_len(type);
    if (hdr_len == 0U) {
      fprintf(stderr, "hci_uart: dropped a byte of no packet type (0x%02x)\n", type);
      continue;
    }

    prv_read(s_pkt, hdr_len);
    len = hdr_len + prv_payload_len(type, s_pkt);
    if (len > sizeof(s_pkt)) {
      fprintf(stderr, "hci_uart: packet of %u bytes too long, dropped\n", (unsigned int)len);
      for (size_t i = hdr_len; i < len; i++) {
        prv_read(&type, 1U);
      }
      continue;
    }
    prv_read(&s_pkt[hdr_len], len - hdr_len);

    ret = pbl_bt_hci_tx_begin(BT_HCI, type, len);
    if (ret == 0) {
      ret = pbl_bt_hci_tx_write(BT_HCI, s_pkt, len);
      int end_ret = pbl_bt_hci_tx_end(BT_HCI);
      ret = (ret != 0) ? ret : end_ret;
    }
    if (ret != 0) {
      fprintf(stderr, "hci_uart: controller refused a packet (%d)\n", ret);
    }
  }
}

int main(void) {
  struct pbl_uart_config cfg;
  int ret;

  ret = pbl_bt_hci_open(BT_HCI, prv_hci_rx, nullptr);
  if (ret != 0) {
    fprintf(stderr, "hci_uart: controller failed to open (%d)\n", ret);
    return ret;
  }

  const struct pbl_thread_attr attr = {
    .name = "HciC2H",
    .entry = prv_c2h_main,
    .prio = CONFIG_KERNEL_MAIN_THREAD_PRIO,
    .privileged = true,
    .stack = s_c2h_stack,
    .stack_size = sizeof(s_c2h_stack),
  };
  ret = pbl_thread_create(&s_c2h_thread, &attr);
  if (ret != 0) {
    fprintf(stderr, "hci_uart: thread failed (%d)\n", ret);
    return ret;
  }

  ret = pbl_uart_config_get(BT_HCI_HOST_UART, &cfg);
  if (ret == 0) {
    ret = pbl_uart_rx_enable(BT_HCI_HOST_UART, prv_uart_rx, nullptr);
  }
  if (ret != 0) {
    fprintf(stderr, "hci_uart: UART failed (%d)\n", ret);
    return ret;
  }

  printf("hci_uart: controller up, H4 on the host UART at %u baud\n", (unsigned int)cfg.baudrate);

  prv_h2c();

  return 0;
}
