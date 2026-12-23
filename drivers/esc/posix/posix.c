/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "posix_bottom.h"

#include <errno.h>
#include <stdatomic.h>
#include <string.h>

#include <pbl/drivers/esc/posix.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bits.h>
#include <pbl/util/byteorder.h>

#include <pbl_arch_posix.h>

PBL_LOG_MODULE_DEFINE(driver_esc_posix, CONFIG_DRIVER_ESC_LOG_LEVEL);

#define MEM_SIZE 0x3000U
#define NUM_FMMU 8U
#define NUM_SM   8U
#define SII_MAX  4096U
// SII configuration area, loaded into the registers, its checksum in the last word
#define SII_CONFIG_LEN 16U

#define ESC_TYPE     0x04U
#define ESC_REVISION 0x01U
#define ESC_BUILD    0x0001U

#define FMMU_SIZE 0x10U
#define SM_SIZE   0x08U

#define ETH_HDR_LEN    14U
#define ETH_SRC        6U
#define ETH_TYPE       12U
#define ETHERTYPE_ECAT 0x88a4U
// Locally administered, set in the source address of every processed frame
#define ETH_SRC_LOCAL 0x02U

#define ECAT_HDR_LEN    2U
#define ECAT_LEN_MASK   0x07ffU
#define ECAT_TYPE_SHIFT 12U
#define ECAT_TYPE_DLPDU 1U

#define DG_HDR_LEN  10U
#define DG_WKC_LEN  2U
#define DG_CMD      0U
#define DG_ADP      2U
#define DG_ADO      4U
#define DG_LEN      6U
#define DG_IRQ      8U
#define DG_LEN_MASK 0x07ffU
#define DG_LEN_MORE PBL_BIT(15)
#define DG_DATA_MAX 1500U

enum pbl_esc_posix__cmd {
  CMD_NOP,
  CMD_APRD,
  CMD_APWR,
  CMD_APRW,
  CMD_FPRD,
  CMD_FPWR,
  CMD_FPRW,
  CMD_BRD,
  CMD_BWR,
  CMD_BRW,
  CMD_LRD,
  CMD_LWR,
  CMD_LRW,
  CMD_ARMW,
  CMD_FRMW,
};

#define OP_READ  PBL_BIT(0)
#define OP_WRITE PBL_BIT(1)
// Read data ORed into the datagram, as broadcast reads do
#define OP_OR PBL_BIT(2)

// What a register write leaves to do once the whole access is written
#define POST_AL_CONTROL PBL_BIT(0)
#define POST_AL_STATUS  PBL_BIT(1)
#define POST_SII        PBL_BIT(2)
#define POST_DC_LATCH   PBL_BIT(3)
#define POST_DC_SYNC    PBL_BIT(4)

#define SM_IRQ_MASK  (PBL_ESC_SM_STATUS_WRITTEN | PBL_ESC_SM_STATUS_READ)
#define AL_EVENT_SMS (0xffU << 8)
#define ECAT_EV_SMS  (0xffU << 4)

#define DL_STATUS                                                                    \
  (PBL_ESC_DL_STATUS_PDI_WD | PBL_ESC_DL_STATUS_LINK(0) | PBL_ESC_DL_STATUS_COM(0) | \
   PBL_ESC_DL_STATUS_LOOP(1) | PBL_ESC_DL_STATUS_LOOP(2) | PBL_ESC_DL_STATUS_LOOP(3))

// Buffers of a SyncManager in 3-buffer mode, the n-th at its start plus n times its length
struct pbl_esc_posix__sm {
  uint8_t ecat;
  uint8_t pdi;
  uint8_t next;
  // The next buffer holds data the reading side has not taken yet
  bool fresh;
};

static struct {
  uint8_t mem[MEM_SIZE];
  struct pbl_esc_posix__sm sm[NUM_SM];
  uint8_t sii[SII_MAX];
  size_t sii_len;
  // SyncManagers whose activation changed, until the PDI reads it
  uint8_t sm_changed;
  uint32_t irq_level;
  bool events;
  uint64_t frame_time;
  bool sync0;
  uint64_t sync0_next;
  uint8_t in[DG_DATA_MAX];
  uint8_t tmp[DG_DATA_MAX];
} s_esc;

static atomic_uint s_pending;

static uint16_t prv_get16(uint16_t addr) {
  return pbl_get_le16(&s_esc.mem[addr]);
}

static uint32_t prv_get32(uint16_t addr) {
  return pbl_get_le32(&s_esc.mem[addr]);
}

static uint64_t prv_get64(uint16_t addr) {
  return pbl_get_le64(&s_esc.mem[addr]);
}

static void prv_put16(uint16_t addr, uint16_t val) {
  pbl_put_le16(val, &s_esc.mem[addr]);
}

static void prv_put32(uint16_t addr, uint32_t val) {
  pbl_put_le32(val, &s_esc.mem[addr]);
}

static void prv_put64(uint16_t addr, uint64_t val) {
  pbl_put_le64(val, &s_esc.mem[addr]);
}

static bool prv_in(uint32_t addr, uint32_t start, uint32_t len) {
  return addr >= start && addr < start + len;
}

static bool prv_overlaps(uint32_t addr, size_t len, uint32_t start, uint32_t size) {
  return addr < start + size && start < addr + len;
}

static void prv_signal(uint32_t events) {
  if (s_esc.events) {
    (void)atomic_fetch_or(&s_pending, events);
  }
}

static uint64_t prv_system_time(uint64_t local) {
  return local + prv_get64(PBL_ESC_REG_DC_SYSTEM_OFFSET);
}

static uint16_t prv_sm_reg(unsigned int n, uint16_t off) {
  return (uint16_t)(PBL_ESC_REG_SM(n) + off);
}

static bool prv_sm_active(unsigned int n) {
  return (s_esc.mem[prv_sm_reg(n, PBL_ESC_SM_ACTIVATE)] & PBL_ESC_SM_ACTIVATE_ENABLE) != 0U &&
         (s_esc.mem[prv_sm_reg(n, PBL_ESC_SM_PDI_CONTROL)] & PBL_ESC_SM_PDI_DEACTIVATE) == 0U &&
         prv_get16(prv_sm_reg(n, PBL_ESC_SM_LEN)) != 0U;
}

static bool prv_sm_mailbox(unsigned int n) {
  return (s_esc.mem[prv_sm_reg(n, PBL_ESC_SM_CONTROL)] & PBL_ESC_SM_CONTROL_MODE) ==
         PBL_ESC_SM_CONTROL_MAILBOX;
}

// The master writes it and the PDI reads it, or else the other way round
static bool prv_sm_ecat_writes(unsigned int n) {
  return (s_esc.mem[prv_sm_reg(n, PBL_ESC_SM_CONTROL)] & PBL_ESC_SM_CONTROL_DIR) ==
         PBL_ESC_SM_CONTROL_WRITE;
}

static uint16_t prv_sm_start(unsigned int n) {
  return prv_get16(prv_sm_reg(n, PBL_ESC_SM_START));
}

static uint16_t prv_sm_len(unsigned int n) {
  return prv_get16(prv_sm_reg(n, PBL_ESC_SM_LEN));
}

// Whether the access touches the area of SyncManager n, which is active
static bool prv_sm_touches(unsigned int n, uint32_t addr, size_t len) {
  return prv_sm_active(n) && prv_overlaps(addr, len, prv_sm_start(n), prv_sm_len(n));
}

static bool prv_sm_first(unsigned int n, uint32_t addr, size_t len) {
  return prv_in(prv_sm_start(n), addr, (uint32_t)len);
}

static bool prv_sm_last(unsigned int n, uint32_t addr, size_t len) {
  return prv_in((uint32_t)prv_sm_start(n) + prv_sm_len(n) - 1U, addr, (uint32_t)len);
}

static void prv_sm_swap(uint8_t *a, uint8_t *b) {
  uint8_t t = *a;

  *a = *b;
  *b = t;
}

static void prv_sm_reset(unsigned int n) {
  s_esc.mem[prv_sm_reg(n, PBL_ESC_SM_STATUS)] = PBL_ESC_SM_STATUS_BUFFER;
  s_esc.sm[n] = (struct pbl_esc_posix__sm){.ecat = 0U, .pdi = 1U, .next = 2U};
}

// The writing side completed the buffer
static void prv_sm_written(unsigned int n, uint8_t *writer) {
  uint8_t *status = &s_esc.mem[prv_sm_reg(n, PBL_ESC_SM_STATUS)];

  if (prv_sm_mailbox(n)) {
    *status |= PBL_ESC_SM_STATUS_MBX_FULL;
  } else {
    prv_sm_swap(writer, &s_esc.sm[n].next);
    s_esc.sm[n].fresh = true;
    *status = (uint8_t)((*status & ~PBL_ESC_SM_STATUS_BUFFER) | (s_esc.sm[n].next << 4));
  }
  *status |= PBL_ESC_SM_STATUS_WRITTEN;
}

// The reading side opened the buffer
static void prv_sm_opened(unsigned int n, uint8_t *reader) {
  if (!prv_sm_mailbox(n) && s_esc.sm[n].fresh) {
    prv_sm_swap(reader, &s_esc.sm[n].next);
    s_esc.sm[n].fresh = false;
  }
  s_esc.mem[prv_sm_reg(n, PBL_ESC_SM_STATUS)] &= (uint8_t)~PBL_ESC_SM_STATUS_WRITTEN;
}

// The reading side read the buffer to its end
static void prv_sm_read(unsigned int n) {
  uint8_t *status = &s_esc.mem[prv_sm_reg(n, PBL_ESC_SM_STATUS)];

  if (prv_sm_mailbox(n)) {
    if ((*status & PBL_ESC_SM_STATUS_MBX_FULL) == 0U) {
      return;
    }
    *status &= (uint8_t)~PBL_ESC_SM_STATUS_MBX_FULL;
  }
  *status |= PBL_ESC_SM_STATUS_READ;
}

// Whether the SyncManagers let the master make the access
static bool prv_ecat_allowed(uint32_t addr, size_t len, bool write) {
  for (unsigned int n = 0U; n < NUM_SM; n++) {
    bool full;

    if (!prv_sm_touches(n, addr, len)) {
      continue;
    }
    if (write != prv_sm_ecat_writes(n)) {
      return false;
    }
    full = (s_esc.mem[prv_sm_reg(n, PBL_ESC_SM_STATUS)] & PBL_ESC_SM_STATUS_MBX_FULL) != 0U;
    if (prv_sm_mailbox(n) && full == write) {
      return false;
    }
  }

  return true;
}

static void prv_ecat_open(uint32_t addr, size_t len, bool write) {
  for (unsigned int n = 0U; n < NUM_SM; n++) {
    if (!prv_sm_touches(n, addr, len) || !prv_sm_first(n, addr, len)) {
      continue;
    }
    if (write) {
      s_esc.mem[prv_sm_reg(n, PBL_ESC_SM_STATUS)] &= (uint8_t)~PBL_ESC_SM_STATUS_READ;
    } else {
      prv_sm_opened(n, &s_esc.sm[n].ecat);
    }
  }
}

static void prv_ecat_close(uint32_t addr, size_t len, bool write) {
  for (unsigned int n = 0U; n < NUM_SM; n++) {
    if (!prv_sm_touches(n, addr, len) || !prv_sm_last(n, addr, len)) {
      continue;
    }
    if (write) {
      prv_sm_written(n, &s_esc.sm[n].ecat);
    } else {
      prv_sm_read(n);
    }
  }
}

// Whether the SyncManagers let the PDI write: not into what the master writes, nor into a full
// mailbox
static bool prv_pdi_allowed(uint32_t addr, size_t len) {
  for (unsigned int n = 0U; n < NUM_SM; n++) {
    bool full;

    if (!prv_sm_touches(n, addr, len)) {
      continue;
    }
    full = (s_esc.mem[prv_sm_reg(n, PBL_ESC_SM_STATUS)] & PBL_ESC_SM_STATUS_MBX_FULL) != 0U;
    if (prv_sm_ecat_writes(n) || (prv_sm_mailbox(n) && full)) {
      return false;
    }
  }

  return true;
}

static void prv_pdi_open(uint32_t addr, size_t len, bool write) {
  for (unsigned int n = 0U; n < NUM_SM; n++) {
    if (!prv_sm_touches(n, addr, len) || !prv_sm_first(n, addr, len) ||
        write == prv_sm_ecat_writes(n)) {
      continue;
    }
    if (write) {
      s_esc.mem[prv_sm_reg(n, PBL_ESC_SM_STATUS)] &= (uint8_t)~PBL_ESC_SM_STATUS_READ;
    } else {
      prv_sm_opened(n, &s_esc.sm[n].pdi);
    }
  }
}

static void prv_pdi_close(uint32_t addr, size_t len, bool write) {
  for (unsigned int n = 0U; n < NUM_SM; n++) {
    if (!prv_sm_touches(n, addr, len) || !prv_sm_last(n, addr, len) ||
        write == prv_sm_ecat_writes(n)) {
      continue;
    }
    if (write) {
      prv_sm_written(n, &s_esc.sm[n].pdi);
    } else {
      prv_sm_read(n);
    }
  }
}

// Address of the byte at addr in the buffer the side accesses, MEM_SIZE outside the memory
static uint32_t prv_map(uint32_t addr, bool pdi) {
  for (unsigned int n = 0U; n < NUM_SM; n++) {
    uint32_t start = prv_sm_start(n);
    uint32_t len = prv_sm_len(n);

    if (prv_sm_active(n) && !prv_sm_mailbox(n) && prv_in(addr, start, len)) {
      addr += len * (pdi ? s_esc.sm[n].pdi : s_esc.sm[n].ecat);
      break;
    }
  }

  return (addr < MEM_SIZE) ? addr : MEM_SIZE;
}

static void prv_update(void) {
  uint32_t al = prv_get32(PBL_ESC_REG_AL_EVENT) & ~AL_EVENT_SMS;
  uint16_t ecat = prv_get16(PBL_ESC_REG_ECAT_EVENT) & (uint16_t)~ECAT_EV_SMS;
  uint32_t level;

  for (unsigned int n = 0U; n < NUM_SM; n++) {
    uint8_t control = s_esc.mem[prv_sm_reg(n, PBL_ESC_SM_CONTROL)];
    uint8_t status = s_esc.mem[prv_sm_reg(n, PBL_ESC_SM_STATUS)] & SM_IRQ_MASK;
    // The written interrupt goes to the reading side, the read one to the writing side
    uint8_t to_pdi = prv_sm_ecat_writes(n) ? PBL_ESC_SM_STATUS_WRITTEN : PBL_ESC_SM_STATUS_READ;

    if ((control & PBL_ESC_SM_CONTROL_PDI_IRQ) != 0U && (status & to_pdi) != 0U) {
      al |= PBL_ESC_AL_EVENT_SM(n);
    }
    if ((control & PBL_ESC_SM_CONTROL_ECAT_IRQ) != 0U && (status & ~to_pdi) != 0U) {
      ecat |= (uint16_t)PBL_ESC_ECAT_EVENT_SM(n);
    }
  }

  if (s_esc.sm_changed == 0U) {
    al &= ~PBL_ESC_AL_EVENT_SM_CHANGE;
  }
  prv_put32(PBL_ESC_REG_AL_EVENT, al);
  prv_put16(PBL_ESC_REG_ECAT_EVENT, ecat);

  level = al & prv_get32(PBL_ESC_REG_AL_EVENT_MASK);
  if ((level & ~s_esc.irq_level) != 0U) {
    prv_signal(PBL_ESC_EVENT_IRQ);
  }
  s_esc.irq_level = level;
}

static void prv_al_event(uint32_t event, bool set) {
  uint32_t al = prv_get32(PBL_ESC_REG_AL_EVENT);

  prv_put32(PBL_ESC_REG_AL_EVENT, set ? (al | event) : (al & ~event));
}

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

static void prv_sii_load(void) {
  uint16_t control = prv_get16(PBL_ESC_REG_SII_CONTROL);
  uint16_t dl_status = DL_STATUS;
  const uint8_t *sii = s_esc.sii;

  control |= PBL_ESC_SII_CONTROL_LOAD_ERR;
  control &= (uint16_t)~PBL_ESC_SII_CONTROL_CSUM_ERR;

  if (s_esc.sii_len < SII_CONFIG_LEN) {
    goto out;
  }
  if (prv_crc8(sii, SII_CONFIG_LEN - 2U) != sii[SII_CONFIG_LEN - 2U]) {
    control |= PBL_ESC_SII_CONTROL_CSUM_ERR;
    goto out;
  }

  memcpy(&s_esc.mem[PBL_ESC_REG_PDI_CONTROL], &sii[0], 2U);
  memcpy(&s_esc.mem[PBL_ESC_REG_PDI_CONFIG], &sii[2], 2U);
  memcpy(&s_esc.mem[PBL_ESC_REG_DC_PULSE_LENGTH], &sii[4], 2U);
  memcpy(&s_esc.mem[PBL_ESC_REG_PDI_CONFIG_EXT], &sii[6], 2U);
  memcpy(&s_esc.mem[PBL_ESC_REG_STATION_ALIAS], &sii[8], 2U);
  control &= (uint16_t)~PBL_ESC_SII_CONTROL_LOAD_ERR;
  dl_status |= PBL_ESC_DL_STATUS_PDI_OP;

out:
  prv_put16(PBL_ESC_REG_SII_CONTROL, control);
  prv_put16(PBL_ESC_REG_DL_STATUS, dl_status);
}

static void prv_sii_command(void) {
  uint16_t control = prv_get16(PBL_ESC_REG_SII_CONTROL);
  uint32_t addr = prv_get32(PBL_ESC_REG_SII_ADDRESS);
  size_t words = s_esc.sii_len / 2U;
  uint16_t error = 0U;

  switch (control & PBL_ESC_SII_CONTROL_CMD) {
    case 0U:
      break;
    case PBL_ESC_SII_CONTROL_CMD_READ:
      if (addr >= words) {
        error = PBL_ESC_SII_CONTROL_ACK_ERR;
        break;
      }
      for (size_t i = 0U; i < 8U; i++) {
        size_t byte = addr * 2U + i;

        s_esc.mem[PBL_ESC_REG_SII_DATA + i] = (byte < s_esc.sii_len) ? s_esc.sii[byte] : 0xffU;
      }
      break;
    case PBL_ESC_SII_CONTROL_CMD_WRITE:
      if ((control & PBL_ESC_SII_CONTROL_WRITE_EN) == 0U) {
        error = PBL_ESC_SII_CONTROL_WRITE_ERR;
      } else if (addr >= words) {
        error = PBL_ESC_SII_CONTROL_ACK_ERR;
      } else {
        memcpy(&s_esc.sii[addr * 2U], &s_esc.mem[PBL_ESC_REG_SII_DATA], 2U);
      }
      break;
    case PBL_ESC_SII_CONTROL_CMD_RELOAD:
      prv_sii_load();
      control = prv_get16(PBL_ESC_REG_SII_CONTROL);
      break;
    default:
      error = PBL_ESC_SII_CONTROL_ACK_ERR;
      break;
  }

  control &= (uint16_t)~(PBL_ESC_SII_CONTROL_CMD | PBL_ESC_SII_CONTROL_WRITE_EN |
                         PBL_ESC_SII_CONTROL_ACK_ERR | PBL_ESC_SII_CONTROL_WRITE_ERR);
  prv_put16(PBL_ESC_REG_SII_CONTROL, control | error);
}

static void prv_dc_latch(void) {
  for (uint16_t port = 0U; port < 4U; port++) {
    prv_put32(PBL_ESC_REG_DC_RECV_TIME + 4U * port, (uint32_t)s_esc.frame_time);
  }
  prv_put64(PBL_ESC_REG_DC_RECV_TIME_PU, s_esc.frame_time);
}

static void prv_dc_sync(void) {
  const uint8_t act = s_esc.mem[PBL_ESC_REG_DC_ACTIVATION];
  const uint64_t offset = prv_get64(PBL_ESC_REG_DC_SYSTEM_OFFSET);
  const uint64_t cycle = prv_get32(PBL_ESC_REG_DC_SYNC0_CYCLE);
  const uint64_t now = esc_posix_bottom_time_ns();
  uint64_t start = prv_get64(PBL_ESC_REG_DC_START_TIME) - offset;

  s_esc.sync0 =
      (act & PBL_ESC_DC_ACTIVATION_CYCLIC) != 0U && (act & PBL_ESC_DC_ACTIVATION_SYNC0) != 0U;
  if (!s_esc.sync0) {
    return;
  }

  // A start already past goes to the next cycle from it, rather than after the time wraps
  if (start < now && cycle != 0U) {
    start += ((now - start + cycle - 1U) / cycle) * cycle;
  }
  s_esc.sync0_next = start;
}

static uint8_t prv_wmask(uint16_t addr, bool pdi) {
  static const struct {
    uint16_t start;
    uint16_t len;
    uint8_t ecat;
    uint8_t pdi;
  } regs[] = {
    {PBL_ESC_REG_STATION_ADDR, 2U, 0xffU, 0x00U},
    {PBL_ESC_REG_STATION_ALIAS, 2U, 0x00U, 0xffU},
    {PBL_ESC_REG_DL_CONTROL, 4U, 0xffU, 0x00U},
    {PBL_ESC_REG_AL_STATUS, 2U, 0x00U, 0xffU},
    {PBL_ESC_REG_AL_STATUS_CODE, 2U, 0x00U, 0xffU},
    {PBL_ESC_REG_ECAT_EVENT_MASK, 2U, 0xffU, 0x00U},
    {PBL_ESC_REG_AL_EVENT_MASK, 4U, 0x00U, 0xffU},
    {PBL_ESC_REG_WD_DIVIDER, 2U, 0xffU, 0x00U},
    {PBL_ESC_REG_WD_TIME_PDI, 2U, 0xffU, 0x00U},
    {PBL_ESC_REG_WD_TIME_PD, 2U, 0xffU, 0x00U},
    {PBL_ESC_REG_SII_CONFIG, 1U, 0x03U, 0x00U},
    {PBL_ESC_REG_SII_PDI_ACCESS, 1U, 0x00U, 0x01U},
    {PBL_ESC_REG_SII_ADDRESS, 4U, 0xffU, 0x00U},
    {PBL_ESC_REG_SII_DATA, 8U, 0xffU, 0x00U},
    {PBL_ESC_REG_DC_SYSTEM_OFFSET, 8U, 0xffU, 0x00U},
    {PBL_ESC_REG_DC_SYSTEM_DELAY, 4U, 0xffU, 0x00U},
    {PBL_ESC_REG_DC_CYCLIC_UNIT, 1U, 0x31U, 0x00U},
    {PBL_ESC_REG_DC_START_TIME, 8U, 0xffU, 0x00U},
    {PBL_ESC_REG_DC_SYNC0_CYCLE, 8U, 0xffU, 0x00U},
    {PBL_ESC_REG_DC_LATCH_CONTROL, 2U, 0xffU, 0x00U},
    {PBL_ESC_REG_USER_RAM, PBL_ESC_RAM_START - PBL_ESC_REG_USER_RAM, 0xffU, 0xffU},
  };

  if (addr >= PBL_ESC_REG_FMMU(0) && addr < PBL_ESC_REG_FMMU(NUM_FMMU)) {
    uint16_t off = (addr - PBL_ESC_REG_FMMU(0)) % FMMU_SIZE;

    if (pdi || off > PBL_ESC_FMMU_ACTIVATE) {
      return 0x00U;
    }
    return (off == PBL_ESC_FMMU_LOG_START_BIT || off == PBL_ESC_FMMU_LOG_STOP_BIT ||
            off == PBL_ESC_FMMU_PHYS_START_BIT)
               ? 0x07U
               : 0xffU;
  }

  for (size_t i = 0U; i < sizeof(regs) / sizeof(regs[0]); i++) {
    if (prv_in(addr, regs[i].start, regs[i].len)) {
      return pdi ? regs[i].pdi : regs[i].ecat;
    }
  }

  return 0x00U;
}

static void prv_sm_write(uint16_t addr, uint8_t val, bool pdi) {
  unsigned int n = (addr - PBL_ESC_REG_SM(0)) / SM_SIZE;
  uint16_t off = (addr - PBL_ESC_REG_SM(0)) % SM_SIZE;
  uint8_t *reg = &s_esc.mem[addr];
  uint8_t old = *reg;

  if (off == PBL_ESC_SM_ACTIVATE && !pdi) {
    *reg = val & (PBL_ESC_SM_ACTIVATE_ENABLE | PBL_ESC_SM_ACTIVATE_REPEAT | 0xc0U);
    if (*reg != old) {
      s_esc.sm_changed |= (uint8_t)PBL_BIT(n);
      prv_al_event(PBL_ESC_AL_EVENT_SM_CHANGE, true);
    }
    if (((*reg ^ old) & PBL_ESC_SM_ACTIVATE_ENABLE) != 0U) {
      prv_sm_reset(n);
    }
  } else if (off == PBL_ESC_SM_PDI_CONTROL && pdi) {
    *reg = val & (PBL_ESC_SM_PDI_DEACTIVATE | PBL_ESC_SM_PDI_REPEAT_ACK);
    if (((*reg ^ old) & PBL_ESC_SM_PDI_DEACTIVATE) != 0U) {
      prv_sm_reset(n);
    }
  } else if (off < PBL_ESC_SM_STATUS && !pdi &&
             (s_esc.mem[prv_sm_reg(n, PBL_ESC_SM_ACTIVATE)] & PBL_ESC_SM_ACTIVATE_ENABLE) == 0U) {
    *reg = val;
  }
}

static void prv_reg_write(uint16_t addr, uint8_t val, bool pdi, uint32_t *post) {
  uint8_t *reg = &s_esc.mem[addr];
  uint8_t mask;

  if (addr >= PBL_ESC_REG_SM(0) && addr < PBL_ESC_REG_SM(NUM_SM)) {
    prv_sm_write(addr, val, pdi);
    return;
  }

  if (pdi) {
    if (prv_in(addr, PBL_ESC_REG_AL_STATUS, 2U)) {
      *post |= POST_AL_STATUS;
    }
  } else {
    switch (addr) {
      case PBL_ESC_REG_AL_CONTROL:
      case PBL_ESC_REG_AL_CONTROL + 1U:
        // Until the PDI read the last request, unless the controller emulates the device
        if ((prv_get32(PBL_ESC_REG_AL_EVENT) & PBL_ESC_AL_EVENT_CONTROL) != 0U &&
            (s_esc.mem[PBL_ESC_REG_ESC_CONFIG] & PBL_ESC_CONFIG_EMULATION) == 0U) {
          return;
        }
        *reg = val;
        *post |= POST_AL_CONTROL;
        return;
      case PBL_ESC_REG_SII_CONTROL:
        *reg = (uint8_t)((*reg & ~PBL_ESC_SII_CONTROL_WRITE_EN) |
                         (val & PBL_ESC_SII_CONTROL_WRITE_EN));
        return;
      case PBL_ESC_REG_SII_CONTROL + 1U:
        if ((*reg & (PBL_ESC_SII_CONTROL_BUSY >> 8)) == 0U) {
          *reg = (uint8_t)((*reg & ~(PBL_ESC_SII_CONTROL_CMD >> 8)) |
                           (val & (PBL_ESC_SII_CONTROL_CMD >> 8)));
          *post |= POST_SII;
        }
        return;
      case PBL_ESC_REG_DC_RECV_TIME:
        *post |= POST_DC_LATCH;
        return;
      case PBL_ESC_REG_DC_ACTIVATION:
        *reg = val & (PBL_ESC_DC_ACTIVATION_CYCLIC | PBL_ESC_DC_ACTIVATION_SYNC0 |
                      PBL_ESC_DC_ACTIVATION_SYNC1);
        *post |= POST_DC_SYNC;
        return;
      default:
        break;
    }
  }

  mask = prv_wmask(addr, pdi);
  *reg = (uint8_t)((*reg & ~mask) | (val & mask));
}

static void prv_post(uint32_t post) {
  if ((post & POST_AL_CONTROL) != 0U) {
    prv_al_event(PBL_ESC_AL_EVENT_CONTROL, true);
    if ((s_esc.mem[PBL_ESC_REG_ESC_CONFIG] & PBL_ESC_CONFIG_EMULATION) != 0U) {
      prv_put16(PBL_ESC_REG_AL_STATUS, prv_get16(PBL_ESC_REG_AL_CONTROL) & PBL_ESC_AL_STATE_MASK);
    }
  }
  if ((post & POST_AL_STATUS) != 0U) {
    prv_put16(PBL_ESC_REG_ECAT_EVENT,
              prv_get16(PBL_ESC_REG_ECAT_EVENT) | PBL_ESC_ECAT_EVENT_AL_STATUS);
  }
  if ((post & POST_SII) != 0U) {
    prv_sii_command();
  }
  if ((post & POST_DC_LATCH) != 0U) {
    prv_dc_latch();
  }
  if ((post & POST_DC_SYNC) != 0U) {
    prv_dc_sync();
  }
}

// Registers whose value depends on when they are read
static void prv_refresh(uint32_t addr, size_t len, bool pdi) {
  const uint64_t local = pdi ? esc_posix_bottom_time_ns() : s_esc.frame_time;

  if (prv_overlaps(addr, len, PBL_ESC_REG_DC_SYSTEM_TIME, 8U)) {
    prv_put64(PBL_ESC_REG_DC_SYSTEM_TIME, prv_system_time(local));
  }
  if (s_esc.sync0 && prv_overlaps(addr, len, PBL_ESC_REG_DC_START_TIME, 8U)) {
    prv_put64(PBL_ESC_REG_DC_START_TIME, prv_system_time(s_esc.sync0_next));
  }
}

// Registers whose reading clears events
static void prv_read_done(uint32_t addr, size_t len, bool pdi) {
  if (!pdi) {
    uint16_t ecat = prv_get16(PBL_ESC_REG_ECAT_EVENT);

    if (prv_overlaps(addr, len, PBL_ESC_REG_AL_STATUS, 2U)) {
      ecat &= (uint16_t)~PBL_ESC_ECAT_EVENT_AL_STATUS;
    }
    if (prv_overlaps(addr, len, PBL_ESC_REG_DL_STATUS, 2U)) {
      ecat &= (uint16_t)~PBL_ESC_ECAT_EVENT_DL_STATUS;
    }
    prv_put16(PBL_ESC_REG_ECAT_EVENT, ecat);
    return;
  }

  if (prv_overlaps(addr, len, PBL_ESC_REG_AL_CONTROL, 2U)) {
    prv_al_event(PBL_ESC_AL_EVENT_CONTROL, false);
  }
  for (unsigned int n = 0U; n < NUM_SM; n++) {
    if (prv_in(prv_sm_reg(n, PBL_ESC_SM_ACTIVATE), addr, (uint32_t)len)) {
      s_esc.sm_changed &= (uint8_t)~PBL_BIT(n);
    }
  }
  if (prv_overlaps(addr, len, PBL_ESC_REG_DC_SYNC0_STATUS, 1U)) {
    s_esc.mem[PBL_ESC_REG_DC_SYNC0_STATUS] &= (uint8_t)~PBL_ESC_DC_SYNC_STATUS;
    prv_al_event(PBL_ESC_AL_EVENT_SYNC0, false);
  }
  if (prv_overlaps(addr, len, PBL_ESC_REG_WD_STATUS_PD, 1U)) {
    prv_al_event(PBL_ESC_AL_EVENT_WD_PD, false);
  }
}

static void prv_mem_read(uint32_t addr, uint8_t *buf, size_t len, bool pdi) {
  prv_refresh(addr, len, pdi);
  for (size_t i = 0U; i < len; i++) {
    uint32_t a = prv_map(addr + i, pdi);

    buf[i] = (a < MEM_SIZE) ? s_esc.mem[a] : 0U;
  }
  prv_read_done(addr, len, pdi);
}

static void prv_mem_write(uint32_t addr, const uint8_t *buf, size_t len, bool pdi) {
  uint32_t post = 0U;

  for (size_t i = 0U; i < len; i++) {
    uint32_t a = addr + i;

    if (a >= PBL_ESC_RAM_START) {
      a = prv_map(a, pdi);
      if (a < MEM_SIZE) {
        s_esc.mem[a] = buf[i];
      }
    } else {
      prv_reg_write((uint16_t)a, buf[i], pdi, &post);
    }
  }
  prv_post(post);
}

// The bytes as they are, without the side effects of a read
static void prv_mem_peek(uint32_t addr, uint8_t *buf, size_t len) {
  for (size_t i = 0U; i < len; i++) {
    uint32_t a = prv_map(addr + i, false);

    buf[i] = (a < MEM_SIZE) ? s_esc.mem[a] : 0U;
  }
}

static bool prv_ecat_read(uint32_t addr, uint8_t *buf, size_t len) {
  if (!prv_ecat_allowed(addr, len, false)) {
    return false;
  }
  prv_ecat_open(addr, len, false);
  prv_mem_read(addr, buf, len, false);
  prv_ecat_close(addr, len, false);

  return true;
}

static bool prv_ecat_write(uint32_t addr, const uint8_t *buf, size_t len) {
  if (!prv_ecat_allowed(addr, len, true)) {
    return false;
  }
  prv_ecat_open(addr, len, true);
  prv_mem_write(addr, buf, len, false);
  prv_ecat_close(addr, len, true);

  return true;
}

static uint16_t prv_physical(uint16_t ado, uint8_t *data, size_t len, uint32_t ops) {
  bool read = false;
  uint16_t wkc = 0U;

  if ((ops & OP_READ) != 0U && prv_ecat_read(ado, s_esc.tmp, len)) {
    read = true;
    wkc += 1U;
  }
  if ((ops & OP_WRITE) != 0U && prv_ecat_write(ado, data, len)) {
    wkc += ((ops & OP_READ) != 0U) ? 2U : 1U;
  }
  if (read) {
    for (size_t i = 0U; i < len; i++) {
      data[i] = ((ops & OP_OR) != 0U) ? (data[i] | s_esc.tmp[i]) : s_esc.tmp[i];
    }
  }

  return wkc;
}

static void prv_copy_bits(uint8_t *dst, uint64_t dbit, const uint8_t *src, uint64_t sbit,
                          uint64_t n) {
  while (n > 0U) {
    if (dbit % 8U == 0U && sbit % 8U == 0U && n >= 8U) {
      dst[dbit / 8U] = src[sbit / 8U];
      dbit += 8U;
      sbit += 8U;
      n -= 8U;
      continue;
    }
    if ((src[sbit / 8U] & PBL_BIT(sbit % 8U)) != 0U) {
      dst[dbit / 8U] |= (uint8_t)PBL_BIT(dbit % 8U);
    } else {
      dst[dbit / 8U] &= (uint8_t)~PBL_BIT(dbit % 8U);
    }
    dbit++;
    sbit++;
    n--;
  }
}

static uint16_t prv_logical(uint32_t laddr, uint8_t *data, size_t len, uint32_t ops) {
  const uint64_t d0 = (uint64_t)laddr * 8U;
  const uint64_t d1 = d0 + (uint64_t)len * 8U - 1U;
  bool read = false;
  bool written = false;

  memcpy(s_esc.in, data, len);

  for (unsigned int n = 0U; n < NUM_FMMU; n++) {
    const uint16_t f = (uint16_t)PBL_ESC_REG_FMMU(n);
    const uint8_t type = s_esc.mem[f + PBL_ESC_FMMU_TYPE];
    const uint16_t flen = prv_get16(f + PBL_ESC_FMMU_LEN);
    uint64_t l0;
    uint64_t l1;
    uint64_t o0;
    uint64_t o1;
    uint64_t p0;
    uint64_t bits;
    uint32_t paddr;
    size_t plen;

    if ((s_esc.mem[f + PBL_ESC_FMMU_ACTIVATE] & PBL_ESC_FMMU_ACTIVATE_ENABLE) == 0U || flen == 0U) {
      continue;
    }

    l0 = (uint64_t)prv_get32(f + PBL_ESC_FMMU_LOG_START) * 8U +
         (s_esc.mem[f + PBL_ESC_FMMU_LOG_START_BIT] & 0x07U);
    l1 = ((uint64_t)prv_get32(f + PBL_ESC_FMMU_LOG_START) + flen - 1U) * 8U +
         (s_esc.mem[f + PBL_ESC_FMMU_LOG_STOP_BIT] & 0x07U);
    o0 = (l0 > d0) ? l0 : d0;
    o1 = (l1 < d1) ? l1 : d1;
    if (o0 > o1) {
      continue;
    }

    bits = o1 - o0 + 1U;
    p0 = (uint64_t)prv_get16(f + PBL_ESC_FMMU_PHYS_START) * 8U +
         (s_esc.mem[f + PBL_ESC_FMMU_PHYS_START_BIT] & 0x07U) + (o0 - l0);
    paddr = (uint32_t)(p0 / 8U);
    plen = (size_t)((p0 + bits - 1U) / 8U - paddr + 1U);
    if (paddr > UINT16_MAX || plen > sizeof(s_esc.tmp)) {
      continue;
    }

    if ((ops & OP_READ) != 0U && (type & PBL_ESC_FMMU_TYPE_READ) != 0U &&
        prv_ecat_read(paddr, s_esc.tmp, plen)) {
      prv_copy_bits(data, o0 - d0, s_esc.tmp, p0 % 8U, bits);
      read = true;
    }
    if ((ops & OP_WRITE) != 0U && (type & PBL_ESC_FMMU_TYPE_WRITE) != 0U) {
      prv_mem_peek(paddr, s_esc.tmp, plen);
      prv_copy_bits(s_esc.tmp, p0 % 8U, s_esc.in, o0 - d0, bits);
      if (prv_ecat_write(paddr, s_esc.tmp, plen)) {
        written = true;
      }
    }
  }

  return (uint16_t)((read ? 1U : 0U) + (written ? (((ops & OP_READ) != 0U) ? 2U : 1U) : 0U));
}

static bool prv_addressed(uint16_t adp) {
  return adp == prv_get16(PBL_ESC_REG_STATION_ADDR) ||
         ((prv_get32(PBL_ESC_REG_DL_CONTROL) & PBL_ESC_DL_CONTROL_ALIAS) != 0U &&
          adp == prv_get16(PBL_ESC_REG_STATION_ALIAS));
}

static void prv_datagram(uint8_t *dg) {
  const uint8_t cmd = dg[DG_CMD];
  const uint16_t adp = pbl_get_le16(&dg[DG_ADP]);
  const uint16_t ado = pbl_get_le16(&dg[DG_ADO]);
  const size_t len = pbl_get_le16(&dg[DG_LEN]) & DG_LEN_MASK;
  uint8_t *data = &dg[DG_HDR_LEN];
  uint16_t wkc = 0U;
  uint16_t irq;

  switch (cmd) {
    case CMD_APRD:
    case CMD_APWR:
    case CMD_APRW:
      if (adp == 0U) {
        wkc = prv_physical(ado, data, len, cmd - CMD_APRD + 1U);
      }
      pbl_put_le16(adp + 1U, &dg[DG_ADP]);
      break;
    case CMD_FPRD:
    case CMD_FPWR:
    case CMD_FPRW:
      if (prv_addressed(adp)) {
        wkc = prv_physical(ado, data, len, cmd - CMD_FPRD + 1U);
      }
      break;
    case CMD_BRD:
    case CMD_BWR:
    case CMD_BRW:
      wkc = prv_physical(ado, data, len, (cmd - CMD_BRD + 1U) | OP_OR);
      pbl_put_le16(adp + 1U, &dg[DG_ADP]);
      break;
    case CMD_LRD:
    case CMD_LWR:
    case CMD_LRW:
      wkc = prv_logical(pbl_get_le32(&dg[DG_ADP]), data, len, cmd - CMD_LRD + 1U);
      break;
    case CMD_ARMW:
      wkc = prv_physical(ado, data, len, (adp == 0U) ? OP_READ : OP_WRITE);
      pbl_put_le16(adp + 1U, &dg[DG_ADP]);
      break;
    case CMD_FRMW:
      wkc = prv_physical(ado, data, len, prv_addressed(adp) ? OP_READ : OP_WRITE);
      break;
    default:
      break;
  }

  irq = pbl_get_le16(&dg[DG_IRQ]);
  irq |= prv_get16(PBL_ESC_REG_ECAT_EVENT) & prv_get16(PBL_ESC_REG_ECAT_EVENT_MASK);
  pbl_put_le16(irq, &dg[DG_IRQ]);

  wkc += pbl_get_le16(&data[len]);
  pbl_put_le16(wkc, &data[len]);
}

bool esc_posix_process(uint8_t *frame, size_t len) {
  uint16_t hdr;
  size_t end;
  size_t off;

  if (len < ETH_HDR_LEN + ECAT_HDR_LEN || pbl_get_be16(&frame[ETH_TYPE]) != ETHERTYPE_ECAT) {
    return false;
  }

  hdr = pbl_get_le16(&frame[ETH_HDR_LEN]);
  end = ETH_HDR_LEN + ECAT_HDR_LEN + (hdr & ECAT_LEN_MASK);
  if (end > len) {
    return false;
  }

  frame[ETH_SRC] |= ETH_SRC_LOCAL;
  if ((hdr >> ECAT_TYPE_SHIFT) != ECAT_TYPE_DLPDU) {
    return true;
  }

  // A frame whose datagrams do not fit is dropped, as one with a bad checksum
  off = ETH_HDR_LEN + ECAT_HDR_LEN;
  for (;;) {
    size_t dlen;

    if (off + DG_HDR_LEN > end) {
      return false;
    }
    dlen = pbl_get_le16(&frame[off + DG_LEN]) & DG_LEN_MASK;
    if (dlen > DG_DATA_MAX || off + DG_HDR_LEN + dlen + DG_WKC_LEN > end) {
      return false;
    }
    if ((pbl_get_le16(&frame[off + DG_LEN]) & DG_LEN_MORE) == 0U) {
      break;
    }
    off += DG_HDR_LEN + dlen + DG_WKC_LEN;
  }

  s_esc.frame_time = esc_posix_bottom_time_ns();
  // The write enable of the SII only lasts the frame it is written in
  s_esc.mem[PBL_ESC_REG_SII_CONTROL] &= (uint8_t)~PBL_ESC_SII_CONTROL_WRITE_EN;

  off = ETH_HDR_LEN + ECAT_HDR_LEN;
  for (;;) {
    const uint16_t dg_len = pbl_get_le16(&frame[off + DG_LEN]);

    prv_datagram(&frame[off]);
    if ((dg_len & DG_LEN_MORE) == 0U) {
      break;
    }
    off += DG_HDR_LEN + (dg_len & DG_LEN_MASK) + DG_WKC_LEN;
  }

  prv_update();

  return true;
}

uint64_t esc_posix_tick(void) {
  const uint64_t cycle = prv_get32(PBL_ESC_REG_DC_SYNC0_CYCLE);
  const uint64_t now = esc_posix_bottom_time_ns();

  if (!s_esc.sync0) {
    return UINT64_MAX;
  }
  if (now < s_esc.sync0_next) {
    return s_esc.sync0_next;
  }

  s_esc.mem[PBL_ESC_REG_DC_SYNC0_STATUS] |= PBL_ESC_DC_SYNC_STATUS;
  if ((s_esc.mem[PBL_ESC_REG_SYNC_CONFIG] & PBL_ESC_SYNC_CONFIG_SYNC0_AL_EVENT) != 0U ||
      (prv_get32(PBL_ESC_REG_AL_EVENT_MASK) & PBL_ESC_AL_EVENT_SYNC0) != 0U) {
    prv_al_event(PBL_ESC_AL_EVENT_SYNC0, true);
  }
  prv_signal(PBL_ESC_EVENT_SYNC0);

  // One pulse without a cycle; pulses missed are skipped
  if (cycle == 0U) {
    s_esc.sync0 = false;
  } else {
    s_esc.sync0_next += ((now - s_esc.sync0_next) / cycle + 1U) * cycle;
  }
  prv_update();

  return s_esc.sync0 ? s_esc.sync0_next : UINT64_MAX;
}

void esc_posix_reset(void) {
  memset(s_esc.mem, 0, sizeof(s_esc.mem));

  s_esc.mem[PBL_ESC_REG_TYPE] = ESC_TYPE;
  s_esc.mem[PBL_ESC_REG_REVISION] = ESC_REVISION;
  prv_put16(PBL_ESC_REG_BUILD, ESC_BUILD);
  s_esc.mem[PBL_ESC_REG_FMMU_NUM] = NUM_FMMU;
  s_esc.mem[PBL_ESC_REG_SM_NUM] = NUM_SM;
  s_esc.mem[PBL_ESC_REG_RAM_SIZE] = (MEM_SIZE - PBL_ESC_RAM_START) / 1024U;
  // Port 0 on MII, the others not implemented
  s_esc.mem[PBL_ESC_REG_PORT_DESC] = 0x03U;
  prv_put16(PBL_ESC_REG_FEATURES, PBL_ESC_FEATURE_DC | PBL_ESC_FEATURE_DC_64);
  // Forwarding rule, and the default receive FIFO size
  prv_put32(PBL_ESC_REG_DL_CONTROL, PBL_ESC_DL_CONTROL_FWD_RULE | (0x7U << 16));
  prv_put16(PBL_ESC_REG_DL_STATUS, DL_STATUS);
  prv_put16(PBL_ESC_REG_AL_CONTROL, PBL_ESC_AL_STATE_INIT);
  prv_put16(PBL_ESC_REG_AL_STATUS, PBL_ESC_AL_STATE_INIT);
  prv_put32(PBL_ESC_REG_AL_EVENT_MASK, 0x00ffff0fU);
  prv_put16(PBL_ESC_REG_WD_DIVIDER, 2498U);
  prv_put16(PBL_ESC_REG_WD_TIME_PDI, 1000U);
  prv_put16(PBL_ESC_REG_WD_TIME_PD, 1000U);
  prv_put16(PBL_ESC_REG_WD_STATUS_PD, 0x0001U);
  prv_put16(PBL_ESC_REG_SII_CONTROL,
            PBL_ESC_SII_CONTROL_READ_8 | PBL_ESC_SII_CONTROL_ADDR_2 | PBL_ESC_SII_CONTROL_LOAD_ERR);

  for (unsigned int n = 0U; n < NUM_SM; n++) {
    prv_sm_reset(n);
  }
  s_esc.sm_changed = 0U;
  s_esc.irq_level = 0U;
  s_esc.sync0 = false;
}

static void prv_isr(void *arg) {
  uint32_t events = atomic_exchange(&s_pending, 0U);

  if (events != 0U) {
    pbl_esc_report_events(&pbl_esc_posix, events);
  }
}

void esc_posix_ready(void) {
  if (atomic_load(&s_pending) != 0U) {
    pbl_posix_irq_run(prv_isr, nullptr);
  }
}

// From a firmware thread, the host thread hands the events over
static void prv_kick(void) {
  if (atomic_load(&s_pending) != 0U) {
    esc_posix_bottom_kick();
  }
}

static int prv_init(const struct pbl_esc *esc) {
  return esc_posix_bottom_attached() ? 0 : -ENODEV;
}

static int prv_read(const struct pbl_esc *esc, uint16_t addr, void *buf, size_t len) {
  esc_posix_bottom_lock();
  prv_pdi_open(addr, len, false);
  prv_mem_read(addr, buf, len, true);
  prv_pdi_close(addr, len, false);
  prv_update();
  esc_posix_bottom_unlock();
  prv_kick();

  return 0;
}

static int prv_write(const struct pbl_esc *esc, uint16_t addr, const void *buf, size_t len) {
  esc_posix_bottom_lock();
  if (prv_pdi_allowed(addr, len)) {
    prv_pdi_open(addr, len, true);
    prv_mem_write(addr, buf, len, true);
    prv_pdi_close(addr, len, true);
    prv_update();
  }
  esc_posix_bottom_unlock();
  prv_kick();

  return 0;
}

static int prv_set_events(const struct pbl_esc *esc, bool enable) {
  esc_posix_bottom_lock();
  s_esc.events = enable;
  if (!enable) {
    atomic_store(&s_pending, 0U);
  } else if (s_esc.irq_level != 0U) {
    prv_signal(PBL_ESC_EVENT_IRQ);
  }
  esc_posix_bottom_unlock();
  prv_kick();

  return 0;
}

static int prv_set_sii(const struct pbl_esc *esc, const void *sii, size_t len) {
  bool loaded;

  if (len < SII_CONFIG_LEN || len > SII_MAX || len % 2U != 0U) {
    return -EINVAL;
  }

  esc_posix_bottom_lock();
  memcpy(s_esc.sii, sii, len);
  s_esc.sii_len = len;
  prv_sii_load();
  loaded = (prv_get16(PBL_ESC_REG_SII_CONTROL) & PBL_ESC_SII_CONTROL_LOAD_ERR) == 0U;
  esc_posix_bottom_unlock();

  if (!loaded) {
    PBL_LOG_WRN("SII checksum error, configuration not loaded");
  }

  return 0;
}

static const struct pbl_esc_ops s_ops = {
  .init = prv_init,
  .read = prv_read,
  .write = prv_write,
  .set_events = prv_set_events,
  .set_sii = prv_set_sii,
};

PBL_ESC_STATE_DEFINE(pbl_esc_posix);
const struct pbl_esc pbl_esc_posix =
    PBL_ESC_INIT(pbl_esc_posix, "esc_posix", nullptr, &s_ops, MEM_SIZE);
PBL_DEVICE_REGISTER(pbl_esc_posix, &pbl_esc_posix.dev);
