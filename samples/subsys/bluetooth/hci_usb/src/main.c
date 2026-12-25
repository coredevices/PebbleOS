/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <pbl/drivers/bt_hci.h>
#include <pbl/drivers/usb/udc.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/sem.h>
#include <pbl/kernel/thread.h>
#include <pbl/usb/usbd.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/ringbuf.h>
#include <pbl/util/size.h>

/* The Bluetooth class: wireless controller, RF, Bluetooth programming interface. */
#define BT_CLASS    0xe0U
#define BT_SUBCLASS 0x01U
#define BT_PROTOCOL 0x01U

#define IFACE 0U

#define EP_EVT     (PBL_UDC_EP_IN | 1U)
#define EP_ACL_OUT 0x02U
#define EP_ACL_IN  (PBL_UDC_EP_IN | 2U)

#define EVT_MPS 16U

#define STRING_NAME 1U

/* Header and parameters of the longest command and event. */
#define CMD_MAX (3U + 255U)
#define EVT_MAX (2U + 255U)
/* Room for a BR/EDR ACL packet of 1021 bytes, the largest a controller takes, and its header. */
#define ACL_MAX 1028U

#define ACL_HDR_LEN 4U

static const struct PBL_PACKED {
  struct pbl_usb_desc_iad iad;
  struct pbl_usb_desc_iface iface;
  struct pbl_usb_desc_ep evt;
  struct pbl_usb_desc_ep acl_out;
  struct pbl_usb_desc_ep acl_in;
} s_desc = {
  .iad =
      {
        .bLength = sizeof(struct pbl_usb_desc_iad),
        .bDescriptorType = PBL_USB_DESC_IAD,
        .bFirstInterface = IFACE,
        .bInterfaceCount = 1U,
        .bFunctionClass = BT_CLASS,
        .bFunctionSubClass = BT_SUBCLASS,
        .bFunctionProtocol = BT_PROTOCOL,
        .iFunction = STRING_NAME,
      },
  .iface =
      {
        .bLength = sizeof(struct pbl_usb_desc_iface),
        .bDescriptorType = PBL_USB_DESC_INTERFACE,
        .bInterfaceNumber = IFACE,
        .bNumEndpoints = 3U,
        .bInterfaceClass = BT_CLASS,
        .bInterfaceSubClass = BT_SUBCLASS,
        .bInterfaceProtocol = BT_PROTOCOL,
        .iInterface = STRING_NAME,
      },
  .evt =
      {
        .bLength = sizeof(struct pbl_usb_desc_ep),
        .bDescriptorType = PBL_USB_DESC_ENDPOINT,
        .bEndpointAddress = EP_EVT,
        .bmAttributes = PBL_UDC_EP_INTERRUPT,
        .wMaxPacketSize = PBL_CPU_TO_LE16(EVT_MPS),
        .bInterval = 1U,
      },
  .acl_out =
      {
        .bLength = sizeof(struct pbl_usb_desc_ep),
        .bDescriptorType = PBL_USB_DESC_ENDPOINT,
        .bEndpointAddress = EP_ACL_OUT,
        .bmAttributes = PBL_UDC_EP_BULK,
        .wMaxPacketSize = PBL_CPU_TO_LE16(64U),
      },
  .acl_in = {
    .bLength = sizeof(struct pbl_usb_desc_ep),
    .bDescriptorType = PBL_USB_DESC_ENDPOINT,
    .bEndpointAddress = EP_ACL_IN,
    .bmAttributes = PBL_UDC_EP_BULK,
    .wMaxPacketSize = PBL_CPU_TO_LE16(64U),
  },
};

static const char *const s_strings[] = {
  "Bluetooth HCI",
};

PBL_USBD_FUNCTION_DECLARE(hci);

/* What the controller hands over, cut into events and ACL packets for their endpoints. */
PBL_RINGBUF_DEFINE(s_c2h, 2048);
static PBL_SEM_DEFINE(s_c2h_ready, 0, 1);
static atomic_bool s_c2h_stalled;

static PBL_SEM_DEFINE(s_evt_done, 0, 1);
static PBL_SEM_DEFINE(s_acl_in_done, 0, 1);
static PBL_SEM_DEFINE(s_acl_out_ready, 0, 1);

static atomic_bool s_configured;
static atomic_bool s_acl_out_restart;
static atomic_int s_acl_out_len;

static uint8_t s_cmd[CMD_MAX];
static uint8_t s_evt[EVT_MAX] PBL_ALIGNED(PBL_UDC_BUF_ALIGN);
static uint8_t s_acl_in[ACL_MAX] PBL_ALIGNED(PBL_UDC_BUF_ALIGN);
static uint8_t s_acl_out_buf[512] PBL_ALIGNED(PBL_UDC_BUF_ALIGN);
static uint8_t s_acl_out[ACL_MAX];
static size_t s_acl_out_have;
static size_t s_acl_out_skip;

static struct pbl_thread s_acl_out_thread;
PBL_THREAD_STACK_DEFINE(s_acl_out_stack, 1024);

static uint8_t prv_ep(uint8_t ep) {
  return pbl_usbd_ep(PBL_USBD_FUNCTION(hci), ep);
}

static int prv_send(uint8_t type, const uint8_t *pkt, size_t len) {
  int ret = pbl_bt_hci_tx_begin(BT_HCI, type, len);

  if (ret == 0) {
    ret = pbl_bt_hci_tx_write(BT_HCI, pkt, len);
    int end_ret = pbl_bt_hci_tx_end(BT_HCI);
    ret = (ret != 0) ? ret : end_ret;
  }
  if (ret != 0) {
    fprintf(stderr, "hci_usb: controller refused a packet (%d)\n", ret);
  }

  return ret;
}

/* Commands come as class requests on endpoint 0. */
static int prv_class_request(const struct pbl_usb_setup *setup, uint8_t **data, uint16_t *len) {
  if ((setup->bmRequestType & (PBL_USB_DIR_IN | PBL_USB_TYPE_MASK)) != PBL_USB_TYPE_CLASS ||
      setup->bRequest != 0U) {
    return -ENOTSUP;
  }

  *data = s_cmd;
  *len = sizeof(s_cmd);

  return 0;
}

static void prv_control_out(const struct pbl_usb_setup *setup, const uint8_t *data, uint16_t len) {
  if (len < 3U || len != 3U + data[2]) {
    fprintf(stderr, "hci_usb: command of %u bytes malformed, dropped\n", len);
    return;
  }

  (void)prv_send(PBL_BT_HCI_H4_CMD, data, len);
}

/* One USB packet at a time: a host need not end an ACL packet with a short one. */
static void prv_acl_out_start(void) {
  (void)pbl_udc_ep_queue(UDC, prv_ep(EP_ACL_OUT), s_acl_out_buf, pbl_usbd_bulk_mps());
}

static void prv_configured(bool on) {
  atomic_store(&s_configured, on);
  if (on) {
    atomic_store(&s_acl_out_restart, true);
    prv_acl_out_start();
  } else {
    /* Transfers under way end unreported. */
    pbl_sem_give(&s_evt_done);
    pbl_sem_give(&s_acl_in_done);
  }
}

static void prv_xfer_done(uint8_t ep, int ret) {
  switch (ep) {
    case EP_EVT:
      pbl_sem_give(&s_evt_done);
      break;
    case EP_ACL_IN:
      pbl_sem_give(&s_acl_in_done);
      break;
    case EP_ACL_OUT:
      atomic_store(&s_acl_out_len, ret);
      pbl_sem_give(&s_acl_out_ready);
      break;
    default:
      break;
  }
}

PBL_USBD_FUNCTION_DEFINE(hci) = {
  .desc = &s_desc,
  .desc_len = sizeof(s_desc),
  .strings = s_strings,
  .num_strings = PBL_ARRAY_SIZE(s_strings),
  .configured = prv_configured,
  .class_request = prv_class_request,
  .control_out = prv_control_out,
  .xfer_done = prv_xfer_done,
};

/* An ACL packet can span several USB packets: its header tells where it ends. */
static void prv_acl_out_rx(const uint8_t *data, size_t len) {
  while (len > 0U) {
    size_t want, take;

    if (s_acl_out_skip > 0U) {
      take = PBL_MIN(len, s_acl_out_skip);
      s_acl_out_skip -= take;
      data += take;
      len -= take;
      continue;
    }

    want = (s_acl_out_have < ACL_HDR_LEN) ? ACL_HDR_LEN : ACL_HDR_LEN + pbl_get_le16(&s_acl_out[2]);
    take = PBL_MIN(len, want - s_acl_out_have);
    memcpy(&s_acl_out[s_acl_out_have], data, take);
    s_acl_out_have += take;
    data += take;
    len -= take;
    if (s_acl_out_have < ACL_HDR_LEN) {
      continue;
    }

    want = ACL_HDR_LEN + pbl_get_le16(&s_acl_out[2]);
    if (want > sizeof(s_acl_out)) {
      fprintf(stderr, "hci_usb: ACL packet of %u bytes too long, dropped\n", (unsigned int)want);
      s_acl_out_skip = want - s_acl_out_have;
      s_acl_out_have = 0U;
    } else if (s_acl_out_have == want) {
      (void)prv_send(PBL_BT_HCI_H4_ACL, s_acl_out, want);
      s_acl_out_have = 0U;
    }
  }
}

static void prv_acl_out_main(void *arg) {
  while (true) {
    int len;

    (void)pbl_sem_take(&s_acl_out_ready, PBL_FOREVER);

    if (atomic_exchange(&s_acl_out_restart, false)) {
      s_acl_out_have = 0U;
      s_acl_out_skip = 0U;
    }

    len = atomic_load(&s_acl_out_len);
    if (len > 0) {
      prv_acl_out_rx(s_acl_out_buf, (size_t)len);
    }
    if (len >= 0 && atomic_load(&s_configured)) {
      prv_acl_out_start();
    }
  }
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

static void prv_read(uint8_t *data, size_t len) {
  while (len > 0U) {
    size_t got = pbl_ringbuf_get(&s_c2h, data, len);

    if (got == 0U) {
      if (atomic_exchange(&s_c2h_stalled, false)) {
        pbl_bt_hci_rx_resume(BT_HCI);
      } else {
        (void)pbl_sem_take(&s_c2h_ready, PBL_FOREVER);
      }
      continue;
    }
    data += got;
    len -= got;
  }
}

/* Queues a transfer on an IN endpoint and waits for it to leave. */
static void prv_in_xfer(uint8_t ep, struct pbl_sem *done, uint8_t *data, size_t len) {
  pbl_sem_reset(done);
  if (pbl_udc_ep_queue(UDC, prv_ep(ep), data, len) == 0) {
    (void)pbl_sem_take(done, PBL_FOREVER);
  }
}

/* Sends a packet on an IN endpoint; dropped while not configured. */
static void prv_in(uint8_t ep, struct pbl_sem *done, uint8_t *pkt, size_t len) {
  size_t mps = (ep == EP_EVT) ? EVT_MPS : pbl_usbd_bulk_mps();

  if (!atomic_load(&s_configured)) {
    return;
  }

  prv_in_xfer(ep, done, pkt, len);
  /* The host waits for a short packet to end the transfer. */
  if (len % mps == 0U && atomic_load(&s_configured)) {
    prv_in_xfer(ep, done, nullptr, 0U);
  }
}

/* The controller's H4 stream: events go to the interrupt endpoint, ACL to the bulk one. */
static void prv_c2h(void) {
  while (true) {
    uint8_t type, hdr[ACL_HDR_LEN];
    size_t len;

    prv_read(&type, 1U);
    switch (type) {
      case PBL_BT_HCI_H4_EVT:
        prv_read(s_evt, 2U);
        len = 2U + s_evt[1];
        prv_read(&s_evt[2], len - 2U);
        prv_in(EP_EVT, &s_evt_done, s_evt, len);
        break;
      case PBL_BT_HCI_H4_ACL:
        prv_read(s_acl_in, ACL_HDR_LEN);
        len = ACL_HDR_LEN + pbl_get_le16(&s_acl_in[2]);
        if (len > sizeof(s_acl_in)) {
          fprintf(stderr, "hci_usb: ACL packet of %u bytes too long\n", (unsigned int)len);
          return;
        }
        prv_read(&s_acl_in[ACL_HDR_LEN], len - ACL_HDR_LEN);
        prv_in(EP_ACL_IN, &s_acl_in_done, s_acl_in, len);
        break;
      case PBL_BT_HCI_H4_SCO:
        /* No isochronous interface: synchronous data is not carried. */
        prv_read(hdr, 3U);
        for (len = hdr[2]; len > 0U; len--) {
          prv_read(&type, 1U);
        }
        break;
      default:
        fprintf(stderr, "hci_usb: controller sent packet type 0x%02x\n", type);
        return;
    }
  }
}

int main(void) {
  int ret;

  ret = pbl_bt_hci_open(BT_HCI, prv_hci_rx, nullptr);
  if (ret != 0) {
    fprintf(stderr, "hci_usb: controller failed to open (%d)\n", ret);
    return ret;
  }

  const struct pbl_thread_attr attr = {
    .name = "HciAclOut",
    .entry = prv_acl_out_main,
    .prio = CONFIG_KERNEL_MAIN_THREAD_PRIO,
    .privileged = true,
    .stack = s_acl_out_stack,
    .stack_size = sizeof(s_acl_out_stack),
  };
  ret = pbl_thread_create(&s_acl_out_thread, &attr);
  if (ret != 0) {
    fprintf(stderr, "hci_usb: thread failed (%d)\n", ret);
    return ret;
  }

  ret = pbl_usbd_enable();
  if (ret != 0) {
    fprintf(stderr, "hci_usb: USB device failed (%d)\n", ret);
    return ret;
  }

  printf("hci_usb: controller up, USB Bluetooth device enabled\n");

  prv_c2h();

  return -EPROTO;
}
