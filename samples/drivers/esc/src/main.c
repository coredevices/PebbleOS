/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <pbl/drivers/esc.h>
#include <pbl/kernel/sem.h>
#include <pbl/util/byteorder.h>

#define VENDOR_ID    0x00ec5000U
#define PRODUCT_CODE 0x00000001U
#define REVISION     0x00010000U
#define SERIAL       0x00000001U

#define MBX_OUT 0x1000U
#define MBX_IN  0x1080U
#define MBX_LEN 0x0080U
#define PD_OUT  0x1100U
#define PD_IN   0x1180U
#define PD_LEN  4U
#define SM_OUT  2U
#define SM_IN   3U

#define SII_CONFIG_CRC 14U
#define SII_STRINGS_AT (2U * 0x40U)
#define SII_GENERAL_AT (SII_STRINGS_AT + 4U + 14U)
#define SII_SM_AT      (SII_GENERAL_AT + 4U + 32U)
#define SII_STRINGS    10U
#define SII_GENERAL    30U
#define SII_SM         41U
#define SII_TXPDO      50U
#define SII_RXPDO      51U
#define SII_END        0xffffU
#define SII_UDINT      7U

#define SYNC0_LOG_EVERY 1000U

#define W(v)  (uint8_t)((v) & 0xffU), (uint8_t)(((v) >> 8) & 0xffU)
#define DW(v) W((v) & 0xffffU), W((v) >> 16)

#define SM(start, len, control, type) \
  W(start), W(len), (control) | PBL_ESC_SM_CONTROL_PDI_IRQ, 0U, PBL_ESC_SM_ACTIVATE_ENABLE, (type)

// One PDO of one 32-bit entry, in a SyncManager
#define PDO(category, index, sm, entry) \
  W(category), W(8U), W(index), 1U, (sm), 0U, 0U, W(0U), W(entry), 1U, 0U, SII_UDINT, 32U, W(0U)

// clang-format off
static uint8_t s_sii[] = {
  // PDI on the on-chip bus with device emulation, SYNC0 in the AL event request, 10 us pulses
  W(0x0180U), W(0x0800U), W(1000U), W(0U), W(0U), W(0U), W(0U), W(0U),
  DW(VENDOR_ID), DW(PRODUCT_CODE), DW(REVISION), DW(SERIAL),
  [2 * 0x18] = W(MBX_OUT), W(MBX_LEN), W(MBX_IN), W(MBX_LEN), W(0U),
  // 4 Kbit, version 1
  [2 * 0x3e] = W(3U), W(1U),
  [SII_STRINGS_AT] = W(SII_STRINGS), W(7U), 1U, 12U,
  'P', 'e', 'b', 'b', 'l', 'e', 'O', 'S', ' ', 'E', 'S', 'C',
  // The device name is string 1
  [SII_GENERAL_AT] = W(SII_GENERAL), W(16U), 0U, 0U, 0U, 1U,
  [SII_SM_AT] = W(SII_SM), W(16U),
  SM(MBX_OUT, MBX_LEN, PBL_ESC_SM_CONTROL_MAILBOX | PBL_ESC_SM_CONTROL_WRITE, 1U),
  SM(MBX_IN, MBX_LEN, PBL_ESC_SM_CONTROL_MAILBOX | PBL_ESC_SM_CONTROL_READ, 2U),
  SM(PD_OUT, PD_LEN, PBL_ESC_SM_CONTROL_BUFFERED | PBL_ESC_SM_CONTROL_WRITE, 3U),
  SM(PD_IN, PD_LEN, PBL_ESC_SM_CONTROL_BUFFERED | PBL_ESC_SM_CONTROL_READ, 4U),
  PDO(SII_TXPDO, 0x1a00U, SM_IN, 0x6000U),
  PDO(SII_RXPDO, 0x1600U, SM_OUT, 0x7000U),
  W(SII_END),
};
// clang-format on

static PBL_SEM_DEFINE(s_sem, 0, 1);
static atomic_uint s_events;

static uint8_t prv_crc8(const uint8_t *data, size_t len) {
  uint8_t crc = 0xffU;

  for (size_t i = 0U; i < len; i++) {
    crc ^= data[i];
    for (unsigned int bit = 0U; bit < 8U; bit++) {
      crc = (uint8_t)(((crc & 0x80U) != 0U) ? ((crc << 1) ^ 0x07U) : (crc << 1));
    }
  }

  return crc;
}

// Interrupt context: the main thread reads the controller
static void prv_events(const struct pbl_esc *esc, uint32_t events, void *arg) {
  (void)atomic_fetch_or(&s_events, events);
  pbl_sem_give(&s_sem);
}

// What the master wrote into the output mailbox, which reading takes out of it
static int prv_mailbox(void) {
  uint8_t data[MBX_LEN];
  int ret;

  ret = pbl_esc_read(ESC, MBX_OUT, data, sizeof(data));
  if (ret != 0) {
    return ret;
  }

  printf("esc: mailbox from the master: %02x %02x %02x %02x\n", data[0], data[1], data[2], data[3]);

  return 0;
}

// The outputs come back as the inputs
static int prv_outputs(void) {
  static uint8_t last[PD_LEN];
  uint8_t data[PD_LEN];
  int ret;

  ret = pbl_esc_read(ESC, PD_OUT, data, sizeof(data));
  if (ret != 0) {
    return ret;
  }

  if (memcmp(data, last, sizeof(data)) != 0) {
    printf("esc: outputs 0x%08lx\n", (unsigned long)pbl_get_le32(data));
    memcpy(last, data, sizeof(data));
  }

  return pbl_esc_write(ESC, PD_IN, data, sizeof(data));
}

static int prv_irq(void) {
  uint8_t buf[4];
  uint32_t al;
  int ret;

  ret = pbl_esc_read(ESC, PBL_ESC_REG_AL_EVENT, buf, sizeof(buf));
  if (ret != 0) {
    return ret;
  }
  al = pbl_get_le32(buf);

  if ((al & PBL_ESC_AL_EVENT_CONTROL) != 0U) {
    ret = pbl_esc_read(ESC, PBL_ESC_REG_AL_CONTROL, buf, 2U);
    if (ret != 0) {
      return ret;
    }
    printf("esc: AL control 0x%02x\n", pbl_get_le16(buf));
  }

  if ((al & PBL_ESC_AL_EVENT_SM_CHANGE) != 0U) {
    for (unsigned int n = 0U; n < 4U; n++) {
      ret = pbl_esc_read(ESC, PBL_ESC_REG_SM(n) + PBL_ESC_SM_ACTIVATE, &buf[n], 1U);
      if (ret != 0) {
        return ret;
      }
    }
    printf("esc: SyncManagers activated: %u %u %u %u\n", buf[0] & PBL_ESC_SM_ACTIVATE_ENABLE,
           buf[1] & PBL_ESC_SM_ACTIVATE_ENABLE, buf[2] & PBL_ESC_SM_ACTIVATE_ENABLE,
           buf[3] & PBL_ESC_SM_ACTIVATE_ENABLE);
  }

  if ((al & PBL_ESC_AL_EVENT_SM(0)) != 0U) {
    ret = prv_mailbox();
    if (ret != 0) {
      return ret;
    }
  }

  if ((al & PBL_ESC_AL_EVENT_SM(SM_OUT)) != 0U) {
    ret = prv_outputs();
    if (ret != 0) {
      return ret;
    }
  }

  return 0;
}

int main(void) {
  uint32_t sync0 = 0U;
  uint8_t info[8];
  int ret;

  s_sii[SII_CONFIG_CRC] = prv_crc8(s_sii, SII_CONFIG_CRC);
  ret = pbl_esc_set_sii(ESC, s_sii, sizeof(s_sii));
  if (ret != 0) {
    fprintf(stderr, "esc: SII not taken (%d)\n", ret);
    return ret;
  }

  ret = pbl_esc_read(ESC, PBL_ESC_REG_TYPE, info, sizeof(info));
  if (ret != 0) {
    fprintf(stderr, "esc: read failed (%d)\n", ret);
    return ret;
  }
  printf("esc: type 0x%02x, %u FMMUs, %u SyncManagers, %u KB of RAM\n", info[PBL_ESC_REG_TYPE],
         info[PBL_ESC_REG_FMMU_NUM], info[PBL_ESC_REG_SM_NUM], info[PBL_ESC_REG_RAM_SIZE]);

  ret = pbl_esc_set_callback(ESC, prv_events, nullptr);
  if (ret != 0) {
    fprintf(stderr, "esc: no events (%d)\n", ret);
    return ret;
  }

  printf("esc: ready\n");

  for (;;) {
    uint32_t events;

    (void)pbl_sem_take(&s_sem, PBL_FOREVER);
    events = atomic_exchange(&s_events, 0U);

    if ((events & PBL_ESC_EVENT_IRQ) != 0U) {
      ret = prv_irq();
      if (ret != 0) {
        fprintf(stderr, "esc: access failed (%d)\n", ret);
        return ret;
      }
    }

    if ((events & PBL_ESC_EVENT_SYNC0) != 0U) {
      sync0++;
      if (sync0 == 1U || sync0 % SYNC0_LOG_EVERY == 0U) {
        printf("esc: SYNC0 %lu\n", (unsigned long)sync0);
      }
    }
  }

  return 0;
}
