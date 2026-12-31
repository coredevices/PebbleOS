/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/crc/crc.h>
#include <pbl/devicetree.h>
#include <pbl/drivers/mmc/spi.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/time.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/misc.h>

#define IDLE 0xffU

#define CMD_SEND_IF_COND      8U
#define CMD_STOP_TRANSMISSION 12U
#define CMD_SEND_STATUS       13U
#define CMD_WRITE_MULTIPLE    25U
#define CMD_READ_OCR          58U

#define FRAME_START PBL_BIT(6)
#define FRAME_END   PBL_BIT(0)

// The first byte of every response, whose start bit is clear
#define R1_IDLE        PBL_BIT(0)
#define R1_ERASE_RESET PBL_BIT(1)
#define R1_ILLEGAL     PBL_BIT(2)
#define R1_CRC         PBL_BIT(3)
#define R1_ERASE_SEQ   PBL_BIT(4)
#define R1_ADDRESS     PBL_BIT(5)
#define R1_PARAMETER   PBL_BIT(6)
#define R1_START       PBL_BIT(7)

// The second byte of the card status
#define R2_LOCKED       PBL_BIT(0)
#define R2_LOCK_FAILED  PBL_BIT(1)
#define R2_ERROR        PBL_BIT(2)
#define R2_CC_ERROR     PBL_BIT(3)
#define R2_ECC_FAILED   PBL_BIT(4)
#define R2_WP_VIOLATION PBL_BIT(5)
#define R2_ERASE_PARAM  PBL_BIT(6)
#define R2_OUT_OF_RANGE PBL_BIT(7)

// The status a card gives outside of the SPI mode
#define STATUS_OUT_OF_RANGE   PBL_BIT(31)
#define STATUS_ADDRESS        PBL_BIT(30)
#define STATUS_ERASE_SEQ      PBL_BIT(28)
#define STATUS_ERASE_PARAM    PBL_BIT(27)
#define STATUS_WP_VIOLATION   PBL_BIT(26)
#define STATUS_LOCKED         PBL_BIT(25)
#define STATUS_LOCK_FAILED    PBL_BIT(24)
#define STATUS_ECC_FAILED     PBL_BIT(21)
#define STATUS_CC_ERROR       PBL_BIT(20)
#define STATUS_ERROR          PBL_BIT(19)
#define STATUS_ERASE_RESET    PBL_BIT(13)
#define STATUS_STATE_TRAN     (4U << 9)
#define STATUS_READY_FOR_DATA PBL_BIT(8)

#define TOKEN_BLOCK       0xfeU
#define TOKEN_MULTI_WRITE 0xfcU
#define TOKEN_STOP        0xfdU
#define TOKEN_ERROR_MASK  0xf0U

#define DATA_RESP_MASK     0x1fU
#define DATA_RESP_ACCEPTED 0x05U
#define DATA_RESP_CRC      0x0bU

// A card answers within 8 bytes
#define RESP_POLLS 10U
// The 74 clocks a card takes before its first command
#define POWER_UP_BYTES 10U
#define CRC_LEN        2U

// Longest accesses of the SDXC cards
#define READ_TIMEOUT_MS  100U
#define WRITE_TIMEOUT_MS 500U
// Polls before leaving the CPU to others
#define BUSY_POLLS 64U

static const struct {
  uint8_t bit;
  uint32_t status;
} s_r1_status[] =
    {
      {R1_ERASE_RESET, STATUS_ERASE_RESET},
      {R1_ERASE_SEQ, STATUS_ERASE_SEQ},
      {R1_ADDRESS, STATUS_ADDRESS},
      {R1_PARAMETER, STATUS_OUT_OF_RANGE},
    },
  s_r2_status[] = {
    {R2_LOCKED, STATUS_LOCKED},
    {R2_LOCK_FAILED, STATUS_LOCK_FAILED},
    {R2_ERROR, STATUS_ERROR},
    {R2_CC_ERROR, STATUS_CC_ERROR},
    {R2_ECC_FAILED, STATUS_ECC_FAILED},
    {R2_WP_VIOLATION, STATUS_WP_VIOLATION},
    {R2_ERASE_PARAM, STATUS_ERASE_PARAM},
    {R2_OUT_OF_RANGE, STATUS_OUT_OF_RANGE},
  };

static const struct pbl_spi_dev *prv_spi(const struct pbl_mmc_host *host) {
  return &PBL_CONTAINER_OF(host, const struct pbl_mmc_spi, host)->state->spi;
}

static uint8_t prv_crc7(const uint8_t *data, size_t len) {
  uint8_t crc = 0U;

  for (size_t i = 0U; i < len; i++) {
    crc ^= data[i];
    for (uint32_t bit = 0U; bit < 8U; bit++) {
      crc = (uint8_t)((crc << 1) ^ (((crc & 0x80U) != 0U) ? 0x12U : 0U));
    }
  }

  return crc;
}

// The card takes a high data line for no command, so reads write ones
static int prv_read(const struct pbl_spi_dev *spi, void *buf, uint32_t len) {
  const struct pbl_spi_xfer xfer = {.tx_buf = buf, .rx_buf = buf, .len = len};

  memset(buf, IDLE, len);

  return pbl_spi_transfer(spi, &xfer, 1U);
}

// Read until a byte other than the idle one, or the idle one after busy
static int prv_wait(const struct pbl_spi_dev *spi, bool busy, uint32_t timeout_ms, uint8_t *byte) {
  const uint64_t start = pbl_uptime_ms();
  uint32_t polls = 0U;
  int ret;

  while (true) {
    const bool expired = pbl_uptime_ms() - start > timeout_ms;

    ret = prv_read(spi, byte, 1U);
    if (ret != 0) {
      return ret;
    }

    if ((*byte == IDLE) == busy) {
      return 0;
    }

    if (expired) {
      return -ETIMEDOUT;
    }

    if (++polls > BUSY_POLLS) {
      pbl_sleep_ms(1U);
    }
  }
}

static int prv_command(const struct pbl_spi_dev *spi, const struct pbl_mmc_cmd *cmd, uint8_t *r1) {
  uint8_t frame[8] = {IDLE, FRAME_START | cmd->opcode};
  // A stuff byte comes before the response that ends a read
  const uint32_t len = (cmd->opcode == CMD_STOP_TRANSMISSION) ? 8U : 7U;
  int ret;

  pbl_put_be32(cmd->arg, &frame[2]);
  frame[6] = prv_crc7(&frame[1], 5U) | FRAME_END;
  frame[7] = IDLE;

  ret = pbl_spi_write(spi, frame, len);
  if (ret != 0) {
    return ret;
  }

  for (uint32_t i = 0U; i < RESP_POLLS; i++) {
    ret = prv_read(spi, r1, 1U);
    if (ret != 0) {
      return ret;
    }

    if ((*r1 & R1_START) == 0U) {
      return 0;
    }
  }

  return -ETIMEDOUT;
}

static int prv_response(const struct pbl_spi_dev *spi, struct pbl_mmc_cmd *cmd, uint8_t r1) {
  uint32_t status = STATUS_READY_FOR_DATA;
  uint8_t extra[4];
  int ret;

  if ((r1 & R1_CRC) != 0U) {
    return -EILSEQ;
  }

  // Outside of the SPI mode, a card does not answer a command it does not know
  if ((r1 & R1_ILLEGAL) != 0U) {
    return -ETIMEDOUT;
  }

  if (cmd->opcode == CMD_SEND_IF_COND || cmd->opcode == CMD_READ_OCR) {
    ret = prv_read(spi, extra, 4U);
    cmd->resp[0] = pbl_get_be32(extra);
    return ret;
  }

  if ((r1 & R1_IDLE) == 0U) {
    status |= STATUS_STATE_TRAN;
  }
  for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_r1_status); i++) {
    if ((r1 & s_r1_status[i].bit) != 0U) {
      status |= s_r1_status[i].status;
    }
  }

  if (cmd->opcode == CMD_SEND_STATUS) {
    ret = prv_read(spi, extra, 1U);
    if (ret != 0) {
      return ret;
    }
    for (size_t i = 0U; i < PBL_ARRAY_SIZE(s_r2_status); i++) {
      if ((extra[0] & s_r2_status[i].bit) != 0U) {
        status |= s_r2_status[i].status;
      }
    }
  }

  cmd->resp[0] = status;

  return 0;
}

static int prv_read_blocks(const struct pbl_spi_dev *spi, const struct pbl_mmc_data *data) {
  uint8_t *buf = data->buf;
  uint8_t crc[CRC_LEN];
  uint8_t token;
  int ret;

  for (uint32_t i = 0U; i < data->blocks; i++, buf += data->blksz) {
    ret = prv_wait(spi, false, READ_TIMEOUT_MS, &token);
    if (ret != 0) {
      return ret;
    }
    if (token != TOKEN_BLOCK) {
      return -EIO;
    }

    ret = prv_read(spi, buf, data->blksz);
    if (ret != 0) {
      return ret;
    }

    ret = prv_read(spi, crc, CRC_LEN);
    if (ret != 0) {
      return ret;
    }
    if (pbl_crc16_xmodem(0U, buf, data->blksz) != pbl_get_be16(crc)) {
      return -EILSEQ;
    }
  }

  return 0;
}

static int prv_write_blocks(const struct pbl_spi_dev *spi, const struct pbl_mmc_data *data,
                            bool multi) {
  const uint8_t start[] = {IDLE, multi ? TOKEN_MULTI_WRITE : TOKEN_BLOCK};
  const uint8_t stop[] = {TOKEN_STOP, IDLE};
  const uint8_t *buf = data->buf;
  uint8_t byte;
  int ret = 0;

  for (uint32_t i = 0U; i < data->blocks && ret == 0; i++, buf += data->blksz) {
    uint8_t crc[CRC_LEN];
    const struct pbl_spi_xfer xfers[] = {
      {.tx_buf = start, .len = sizeof(start)},
      {.tx_buf = buf, .len = data->blksz},
      {.tx_buf = crc, .len = sizeof(crc)},
    };

    pbl_put_be16(pbl_crc16_xmodem(0U, buf, data->blksz), crc);
    ret = pbl_spi_transfer(spi, xfers, PBL_ARRAY_SIZE(xfers));
    if (ret != 0) {
      return ret;
    }

    ret = prv_read(spi, &byte, 1U);
    if (ret != 0) {
      return ret;
    }
    if ((byte & DATA_RESP_MASK) != DATA_RESP_ACCEPTED) {
      ret = ((byte & DATA_RESP_MASK) == DATA_RESP_CRC) ? -EILSEQ : -EIO;
    }

    if (prv_wait(spi, true, WRITE_TIMEOUT_MS, &byte) != 0) {
      return -ETIMEDOUT;
    }
  }

  if (multi) {
    int stop_ret = pbl_spi_write(spi, stop, sizeof(stop));

    if (stop_ret == 0) {
      stop_ret = prv_wait(spi, true, WRITE_TIMEOUT_MS, &byte);
    }
    if (ret == 0) {
      ret = stop_ret;
    }
  }

  return ret;
}

static int prv_request_selected(const struct pbl_spi_dev *spi, struct pbl_mmc_cmd *cmd,
                                const struct pbl_mmc_data *data) {
  uint8_t byte;
  int ret;

  ret = prv_command(spi, cmd, &byte);
  if (ret != 0) {
    return ret;
  }

  ret = prv_response(spi, cmd, byte);
  if (ret != 0) {
    return ret;
  }

  if ((cmd->flags & PBL_MMC_RSP_BUSY) != 0U) {
    ret = prv_wait(spi, true, WRITE_TIMEOUT_MS, &byte);
    if (ret != 0) {
      return ret;
    }
  }

  // A card that refused the command moves no data
  if (data == nullptr || (byte & ~R1_IDLE) != 0U) {
    return (data == nullptr) ? 0 : -EIO;
  }

  return data->write ? prv_write_blocks(spi, data, cmd->opcode == CMD_WRITE_MULTIPLE)
                     : prv_read_blocks(spi, data);
}

static int prv_request(const struct pbl_mmc_host *host, struct pbl_mmc_cmd *cmd,
                       const struct pbl_mmc_data *data) {
  const struct pbl_spi_dev *spi = prv_spi(host);
  uint8_t byte;
  int ret;

  ret = pbl_spi_hold(spi);
  if (ret != 0) {
    return ret;
  }

  pbl_spi_cs_set(spi, true);
  ret = prv_request_selected(spi, cmd, data);
  pbl_spi_cs_set(spi, false);
  // The card releases its data line on the clock after its chip select
  (void)prv_read(spi, &byte, 1U);
  pbl_spi_release(spi);

  return ret;
}

static int prv_set_power(const struct pbl_mmc_spi *mmc, bool on) {
  int ret;

  if (mmc->state->powered == on) {
    return 0;
  }

  ret = on ? pbl_regulator_enable(mmc->vmmc) : pbl_regulator_disable(mmc->vmmc);
  if (ret != 0) {
    return ret;
  }

  mmc->state->powered = on;
  if (mmc->vmmc == nullptr) {
    return 0;
  }

  // Not to feed the card without power
  return on ? pbl_spi_setup(&mmc->state->spi) : pbl_spi_cs_release(&mmc->state->spi);
}

static int prv_set_ios(const struct pbl_mmc_host *host, const struct pbl_mmc_ios *ios) {
  const struct pbl_mmc_spi *mmc = PBL_CONTAINER_OF(host, const struct pbl_mmc_spi, host);
  struct pbl_mmc_spi_state *state = mmc->state;
  uint8_t ones[POWER_UP_BYTES];
  int ret;

  ret = prv_set_power(mmc, ios->power);
  if (ret != 0 || !ios->power || ios->clock_hz == 0U) {
    return ret;
  }

  state->spi.max_hz = ios->clock_hz;

  ret = pbl_spi_hold(&state->spi);
  if (ret != 0) {
    return ret;
  }
  pbl_spi_cs_set(&state->spi, false);
  ret = prv_read(&state->spi, ones, sizeof(ones));
  pbl_spi_release(&state->spi);

  return ret;
}

static int prv_init(const struct pbl_mmc_host *host) {
  return pbl_spi_setup(prv_spi(host));
}

const struct pbl_mmc_host_ops pbl_mmc_spi_ops = {
  .init = prv_init,
  .set_ios = prv_set_ios,
  .request = prv_request,
};

#include PBL_DT_INSTANCES(mmc_spi_slot_mmc)
