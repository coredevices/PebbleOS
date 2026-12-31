/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/drivers/disk/mmc.h>
#include <pbl/drivers/intc.h>
#include <pbl/drivers/mmc/driver.h>
#include <pbl/util/math.h>

#include <fake_mutex.h>
#include <fake_work.h>
#include <pbl_test.h>

#define SECTORS     1024U
#define SECTOR_SIZE 512U
#define RCA         0x1234U

#define R1_APP_CMD        (1U << 5)
#define R1_READY_FOR_DATA (1U << 8)
#define R1_STATE_TRAN     (4U << 9)
#define R1_WP_VIOLATION   (1U << 26)
#define R1_OUT_OF_RANGE   (1U << 31)

enum card_state {
  CARD_IDLE,
  CARD_READY,
  CARD_IDENT,
  CARD_STBY,
  CARD_TRAN,
};

static struct {
  bool present;
  bool v2;
  bool high_capacity;
  bool high_speed;
  bool sdsc_4gb;
  uint32_t min_init_fails;
  bool deaf;
  uint32_t init_clock_hz;
  uint32_t busy_polls;
  uint32_t write_protect_from;
  enum card_state state;
  bool app_cmd;
  uint32_t errors;
  uint32_t serial;
  uint8_t bus_width;
  bool switched;
  uint32_t blocklen;
  uint8_t data[SECTORS * SECTOR_SIZE];
} s_card;

static struct {
  struct pbl_mmc_ios ios;
  uint32_t requests;
  uint32_t max_blocks_seen;
  uint32_t stops;
  int cd;
} s_host;

static struct {
  int level;
  bool no_irq;
  pbl_intc_handler_t handler;
  void *arg;
  bool enabled;
  bool pull;
} s_cd_pin;

static struct {
  struct pbl_disk_listener listener;
  uint32_t inserted;
  uint32_t removed;
} s_media;

int pbl_gpio_configure(const struct pbl_gpio *gpio, uint32_t flags) {
  pbl_test_assert_eq(flags, PBL_GPIO_INPUT);
  s_cd_pin.pull = (gpio->flags & PBL_GPIO_PULL_UP) != 0U;
  return 0;
}

int pbl_gpio_get(const struct pbl_gpio *gpio) {
  return s_cd_pin.level;
}

int pbl_gpio_to_irq(const struct pbl_gpio *gpio, uint32_t type, struct pbl_irq_spec *spec) {
  pbl_test_assert_eq(type, PBL_IRQ_TYPE_EDGE_BOTH);
  *spec = (struct pbl_irq_spec){0};
  return s_cd_pin.no_irq ? -ENOTSUP : 0;
}

int pbl_intc_request(const struct pbl_irq_spec *spec, pbl_intc_handler_t handler, void *arg) {
  s_cd_pin.handler = handler;
  s_cd_pin.arg = arg;
  return 0;
}

int pbl_intc_disable(const struct pbl_irq_spec *spec) {
  s_cd_pin.enabled = false;
  return 0;
}

void pbl_busy_wait_us(uint32_t us) {
}

int pbl_intc_enable(const struct pbl_irq_spec *spec) {
  s_cd_pin.enabled = true;
  return 0;
}

// CSD bits, numbered from bit 0 in resp[3], as the host gives them
static void prv_set_bits(uint32_t resp[4], uint32_t start, uint32_t size, uint32_t value) {
  for (uint32_t i = 0U; i < size; i++) {
    uint32_t bit = start + i;
    uint32_t *word = &resp[3U - bit / 32U];

    if ((value >> i) & 1U) {
      *word |= 1U << (bit % 32U);
    } else {
      *word &= ~(1U << (bit % 32U));
    }
  }
}

static void prv_csd(uint32_t resp[4]) {
  memset(resp, 0, 4U * sizeof(uint32_t));
  // Class 10, switch
  prv_set_bits(resp, 84U, 12U, s_card.high_speed ? 0x5b5U : 0x1b5U);
  if (s_card.high_capacity) {
    prv_set_bits(resp, 126U, 2U, 1U);
    prv_set_bits(resp, 48U, 22U, SECTORS / 1024U - 1U);
  } else {
    // 512-byte blocks, (C_SIZE + 1) * 4 of them, or 4096 * 512 blocks of 2048 bytes
    prv_set_bits(resp, 80U, 4U, s_card.sdsc_4gb ? 11U : 9U);
    prv_set_bits(resp, 47U, 3U, s_card.sdsc_4gb ? 7U : 0U);
    prv_set_bits(resp, 62U, 12U, s_card.sdsc_4gb ? 4095U : SECTORS / 4U - 1U);
  }
}

static uint32_t prv_status(void) {
  uint32_t status = s_card.errors | (s_card.app_cmd ? R1_APP_CMD : 0U);

  if (s_card.state == CARD_TRAN) {
    status |= R1_STATE_TRAN | R1_READY_FOR_DATA;
  }
  s_card.errors = 0U;

  return status;
}

static int prv_transfer(struct pbl_mmc_cmd *cmd, const struct pbl_mmc_data *data) {
  uint32_t sector = s_card.high_capacity ? cmd->arg : cmd->arg / SECTOR_SIZE;
  bool write = cmd->opcode == 24U || cmd->opcode == 25U;

  if (s_card.state != CARD_TRAN || data == nullptr || data->blksz != SECTOR_SIZE ||
      data->write != write || sector + data->blocks > SECTORS) {
    return -EIO;
  }

  if ((cmd->opcode == 17U || cmd->opcode == 24U) != (data->blocks == 1U)) {
    return -EIO;
  }

  s_host.max_blocks_seen = PBL_MAX(s_host.max_blocks_seen, data->blocks);
  cmd->resp[0] = prv_status();

  if (write) {
    if (s_card.write_protect_from != 0U && sector + data->blocks > s_card.write_protect_from) {
      s_card.errors |= R1_WP_VIOLATION;
      return 0;
    }
    memcpy(&s_card.data[sector * SECTOR_SIZE], data->buf, data->blocks * SECTOR_SIZE);
  } else {
    memcpy(data->buf, &s_card.data[sector * SECTOR_SIZE], data->blocks * SECTOR_SIZE);
    // Cards may prefetch past the last block
    if (sector + data->blocks == SECTORS) {
      s_card.errors |= R1_OUT_OF_RANGE;
    }
  }

  return 0;
}

static int prv_request(const struct pbl_mmc_host *host, struct pbl_mmc_cmd *cmd,
                       const struct pbl_mmc_data *data) {
  bool app = s_card.app_cmd;

  pbl_test_assert_eq(s_host.ios.power, true);
  s_host.requests++;

  if (!s_card.present) {
    return (cmd->flags & PBL_MMC_RSP_PRESENT) != 0U ? -ETIMEDOUT : 0;
  }

  if (s_card.deaf && cmd->opcode != 0U) {
    return -ETIMEDOUT;
  }

  s_card.app_cmd = false;

  if (app && cmd->opcode == 41U) {
    if (s_card.busy_polls > 0U) {
      s_card.busy_polls--;
      cmd->resp[0] = 0x00ff8000U;
      return 0;
    }
    s_card.state = CARD_READY;
    cmd->resp[0] =
        0x80ff8000U | ((s_card.high_capacity && (cmd->arg & (1U << 30)) != 0U) ? (1U << 30) : 0U);
    return 0;
  }

  if (app && cmd->opcode == 6U) {
    s_card.bus_width = (cmd->arg == 2U) ? 4U : 1U;
    cmd->resp[0] = prv_status();
    return 0;
  }

  switch (cmd->opcode) {
    case 0U:
      // Deaf to the first identification clocks
      if (s_card.min_init_fails > 0U) {
        s_card.min_init_fails--;
        s_card.deaf = true;
        return 0;
      }
      s_card.deaf = false;
      s_card.init_clock_hz = s_host.ios.clock_hz;
      s_card.state = CARD_IDLE;
      s_card.bus_width = 1U;
      s_card.switched = false;
      return 0;
    case 2U:
      s_card.state = CARD_IDENT;
      memset(cmd->resp, 0, sizeof(cmd->resp));
      cmd->resp[1] = s_card.serial;
      return 0;
    case 3U:
      s_card.state = CARD_STBY;
      cmd->resp[0] = (RCA << 16) | 0x0500U;
      return 0;
    case 6U: {
      uint8_t *status = data->buf;

      pbl_test_assert_eq(data->blksz, 64U);
      pbl_test_assert_eq(s_card.bus_width, s_host.ios.bus_width);
      memset(status, 0, 64U);
      status[13] = s_card.high_speed ? 0x03U : 0x01U;
      status[16] = (s_card.high_speed ? 1U : 0U);
      if ((cmd->arg & (1U << 31)) != 0U && s_card.high_speed) {
        s_card.switched = true;
      }
      cmd->resp[0] = prv_status();
      return 0;
    }
    case 7U:
      if ((cmd->arg >> 16) != RCA) {
        return -ETIMEDOUT;
      }
      s_card.state = CARD_TRAN;
      cmd->resp[0] = prv_status();
      return 0;
    case 8U:
      if (!s_card.v2) {
        return -ETIMEDOUT;
      }
      cmd->resp[0] = cmd->arg & 0xfffU;
      return 0;
    case 9U:
      if ((cmd->arg >> 16) != RCA) {
        return -ETIMEDOUT;
      }
      prv_csd(cmd->resp);
      return 0;
    case 12U:
      s_host.stops++;
      cmd->resp[0] = prv_status();
      return 0;
    case 13U:
      if (s_card.state < CARD_STBY || (cmd->arg >> 16) != RCA) {
        return -ETIMEDOUT;
      }
      cmd->resp[0] = prv_status();
      return 0;
    case 16U:
      s_card.blocklen = cmd->arg;
      cmd->resp[0] = prv_status();
      return 0;
    case 17U:
    case 18U:
    case 24U:
    case 25U:
      return prv_transfer(cmd, data);
    case 55U:
      s_card.app_cmd = true;
      cmd->resp[0] = prv_status();
      return 0;
    default:
      return -ETIMEDOUT;
  }
}

static int prv_set_ios(const struct pbl_mmc_host *host, const struct pbl_mmc_ios *ios) {
  if (!ios->power) {
    s_card.state = CARD_IDLE;
  }
  s_host.ios = *ios;
  return 0;
}

static int prv_get_cd(const struct pbl_mmc_host *host) {
  return s_host.cd;
}

static const struct pbl_mmc_host_ops s_ops = {
  .set_ios = prv_set_ios,
  .request = prv_request,
  .get_cd = prv_get_cd,
};

static const struct pbl_mmc_host_ops s_blind_ops = {
  .set_ios = prv_set_ios,
  .request = prv_request,
};

// Detects the card itself
PBL_MMC_HOST_STATE_DEFINE(s_wide);
static const struct pbl_mmc_host s_wide =
    PBL_MMC_HOST_INIT(s_wide, "wide", nullptr, &s_ops, 48000000U, 4U, 8U, PBL_MMC_CAP_SD_HIGHSPEED,
                      200U, PBL_GPIO_NONE);

// Cannot tell whether it has a card
PBL_MMC_HOST_STATE_DEFINE(s_narrow);
static const struct pbl_mmc_host s_narrow =
    PBL_MMC_HOST_INIT(s_narrow, "narrow", nullptr, &s_blind_ops, 24000000U, 1U, 127U,
                      PBL_MMC_CAP_NEEDS_POLL, 200U, PBL_GPIO_NONE);

// Card detect pin
static const struct pbl_gpio_port *const s_port = (const struct pbl_gpio_port *)&s_cd_pin;
PBL_MMC_HOST_STATE_DEFINE(s_pin);
static const struct pbl_mmc_host s_pin =
    PBL_MMC_HOST_INIT(s_pin, "pin", nullptr, &s_blind_ops, 24000000U, 1U, 127U, 0U, 50U,
                      PBL_GPIO(s_port, 11, PBL_GPIO_ACTIVE_LOW));

// May power the card off, and its card detect pin has a pull-up
PBL_MMC_HOST_STATE_DEFINE(s_saver);
static const struct pbl_mmc_host s_saver = PBL_MMC_HOST_INIT(
    s_saver, "saver", nullptr, &s_blind_ops, 24000000U, 1U, 127U, PBL_MMC_CAP_POWER_OFF_CARD, 50U,
    PBL_GPIO(s_port, 11, PBL_GPIO_ACTIVE_LOW | PBL_GPIO_PULL_UP));

// Soldered down
PBL_MMC_HOST_STATE_DEFINE(s_fixed);
static const struct pbl_mmc_host s_fixed =
    PBL_MMC_HOST_INIT(s_fixed, "fixed", nullptr, &s_blind_ops, 24000000U, 1U, 127U,
                      PBL_MMC_CAP_NONREMOVABLE, 200U, PBL_GPIO_NONE);

PBL_DISK_MMC_DEFINE(s_wide_disk, "wide", &s_wide);
PBL_DISK_MMC_DEFINE(s_narrow_disk, "narrow", &s_narrow);
PBL_DISK_MMC_DEFINE(s_pin_disk, "pin", &s_pin);
PBL_DISK_MMC_DEFINE(s_saver_disk, "saver", &s_saver);
PBL_DISK_MMC_DEFINE(s_fixed_disk, "fixed", &s_fixed);

static void prv_media_changed(const struct pbl_disk *disk, bool present,
                              struct pbl_disk_listener *listener) {
  if (present) {
    s_media.inserted++;
  } else {
    s_media.removed++;
  }
}

static void prv_run_work(void) {
  struct pbl_delayed_work *next;

  while ((next = fake_work_get_next()) != nullptr && fake_work_timeout_ms(next) < 1000U) {
    fake_work_fire(next);
  }
}

static uint8_t s_buf[20U * SECTOR_SIZE];
static uint8_t s_odd_buf[10U * SECTOR_SIZE + 4U] PBL_ALIGNED(4);

PBL_TEST_SETUP(mmc) {
  fake_mutex_reset(true);
  s_wide_device_state = (struct pbl_device_state){0};
  s_narrow_device_state = (struct pbl_device_state){0};
  s_wide_disk_device_state = (struct pbl_device_state){0};
  s_narrow_disk_device_state = (struct pbl_device_state){0};
  s_pin_device_state = (struct pbl_device_state){0};
  s_saver_device_state = (struct pbl_device_state){0};
  s_saver_disk_device_state = (struct pbl_device_state){0};
  s_saver_disk_mmc_state = (struct pbl_disk_mmc_state){0};
  s_saver_disk_disk_state.listeners = nullptr;
  s_fixed_device_state = (struct pbl_device_state){0};
  s_pin_disk_device_state = (struct pbl_device_state){0};
  s_fixed_disk_device_state = (struct pbl_device_state){0};
  s_wide_disk_mmc_state = (struct pbl_disk_mmc_state){0};
  s_narrow_disk_mmc_state = (struct pbl_disk_mmc_state){0};
  s_pin_disk_mmc_state = (struct pbl_disk_mmc_state){0};
  s_fixed_disk_mmc_state = (struct pbl_disk_mmc_state){0};
  s_wide_disk_disk_state.listeners = nullptr;
  s_narrow_disk_disk_state.listeners = nullptr;
  s_pin_disk_disk_state.listeners = nullptr;
  fake_work_cleanup();
  memset(&s_card, 0, sizeof(s_card));
  memset(&s_host, 0, sizeof(s_host));
  memset(&s_cd_pin, 0, sizeof(s_cd_pin));
  memset(&s_media, 0, sizeof(s_media));
  s_media.listener.media_changed = prv_media_changed;
  s_host.cd = 1;
  s_card.present = true;
  s_card.v2 = true;
  s_card.high_capacity = true;
  s_card.high_speed = true;
  s_card.busy_polls = 2U;
}

static void prv_init(const struct pbl_mmc_host *host, const struct pbl_disk *disk, int expected) {
  pbl_test_assert_eq(pbl_device_init(&host->dev), 0);
  pbl_test_assert_eq(pbl_device_init(&disk->dev), expected);
}

PBL_TEST(mmc, class_checks_settings_and_blocks) {
  struct pbl_mmc_cmd cmd = {.opcode = 17U, .flags = PBL_MMC_RSP_R1};
  uint32_t buf[2];
  struct pbl_mmc_data data = {.buf = buf, .blksz = 4U, .blocks = 9U};
  struct pbl_mmc_caps caps;

  pbl_test_assert_eq(pbl_mmc_claim(&s_wide), -ENODEV);
  pbl_test_assert_eq(pbl_device_init(&s_wide.dev), 0);

  pbl_mmc_get_caps(&s_wide, &caps);
  pbl_test_assert_eq(caps.max_hz, 48000000U);
  pbl_test_assert_eq(caps.bus_width, 4U);
  pbl_test_assert_eq(caps.max_blocks, 8U);
  pbl_test_assert_eq(caps.flags, PBL_MMC_CAP_SD_HIGHSPEED);

  pbl_test_assert_eq(pbl_mmc_claim(&s_wide), 0);
  pbl_test_assert_eq(pbl_mmc_set_ios(&s_wide, &(struct pbl_mmc_ios){.bus_width = 8U}), -EINVAL);
  pbl_test_assert_eq(pbl_mmc_set_ios(&s_wide, &(struct pbl_mmc_ios){.bus_width = 2U}), -EINVAL);
  pbl_test_assert_eq(pbl_mmc_set_ios(&s_wide, &(struct pbl_mmc_ios){.bus_width = 4U}), 0);

  pbl_test_assert_eq(pbl_mmc_request(&s_wide, &cmd, &data), -EINVAL);
  data.blocks = 1U;
  data.blksz = 2U;
  pbl_test_assert_eq(pbl_mmc_request(&s_wide, &cmd, &data), -EINVAL);
  data.blksz = 4U;
  data.buf = (uint8_t *)buf + 1;
  pbl_test_assert_eq(pbl_mmc_request(&s_wide, &cmd, &data), -EINVAL);
  pbl_test_assert_eq(s_host.requests, 0U);
  pbl_mmc_release(&s_wide);
}

PBL_TEST(mmc, sdhc_on_a_wide_host) {
  struct pbl_disk_info info;

  prv_init(&s_wide, &s_wide_disk, 0);
  pbl_test_assert_eq(pbl_disk_get_info(&s_wide_disk, &info), 0);
  pbl_test_assert_eq(info.sector_size, SECTOR_SIZE);
  pbl_test_assert_eq(info.sector_count, SECTORS);

  pbl_test_assert_eq(s_card.bus_width, 4U);
  pbl_test_assert_eq(s_host.ios.bus_width, 4U);
  pbl_test_assert_eq(s_card.switched, true);
  pbl_test_assert_eq(s_host.ios.clock_hz, 48000000U);
  pbl_test_assert_eq(s_card.blocklen, 0U);

  for (uint32_t i = 0U; i < sizeof(s_buf); i++) {
    s_buf[i] = (uint8_t)(i * 7U);
  }
  pbl_test_assert_eq(pbl_disk_write(&s_wide_disk, 100U, 20U, s_buf), 0);
  pbl_test_assert_mem_eq(&s_card.data[100U * SECTOR_SIZE], s_buf, sizeof(s_buf));
  pbl_test_assert_eq(s_host.max_blocks_seen, 8U);
  pbl_test_assert_eq(s_host.stops, 3U);

  memset(s_buf, 0, sizeof(s_buf));
  pbl_test_assert_eq(pbl_disk_read(&s_wide_disk, 101U, 1U, s_buf), 0);
  pbl_test_assert_mem_eq(s_buf, &s_card.data[101U * SECTOR_SIZE], SECTOR_SIZE);
  pbl_test_assert_eq(s_host.stops, 3U);
}

PBL_TEST(mmc, sdsc_on_a_narrow_host) {
  struct pbl_disk_info info;

  s_card.v2 = false;
  s_card.high_capacity = false;
  prv_init(&s_narrow, &s_narrow_disk, 0);
  pbl_test_assert_eq(pbl_disk_get_info(&s_narrow_disk, &info), 0);
  pbl_test_assert_eq(info.sector_count, SECTORS);

  pbl_test_assert_eq(s_card.bus_width, 1U);
  pbl_test_assert_eq(s_card.switched, false);
  pbl_test_assert_eq(s_host.ios.clock_hz, 24000000U);
  pbl_test_assert_eq(s_card.blocklen, SECTOR_SIZE);

  memset(s_buf, 0x5a, SECTOR_SIZE * 3U);
  pbl_test_assert_eq(pbl_disk_write(&s_narrow_disk, 5U, 3U, s_buf), 0);
  pbl_test_assert_eq(s_card.data[5U * SECTOR_SIZE - 1U], 0U);
  pbl_test_assert_eq(s_card.data[5U * SECTOR_SIZE], 0x5aU);
  pbl_test_assert_eq(s_card.data[8U * SECTOR_SIZE - 1U], 0x5aU);
  pbl_test_assert_eq(s_card.data[8U * SECTOR_SIZE], 0U);
}

PBL_TEST(mmc, sdsc_of_4_gib) {
  struct pbl_disk_info info;

  s_card.v2 = false;
  s_card.high_capacity = false;
  s_card.sdsc_4gb = true;
  prv_init(&s_narrow, &s_narrow_disk, 0);
  pbl_test_assert_eq(pbl_disk_get_info(&s_narrow_disk, &info), 0);
  pbl_test_assert_eq(info.sector_count, 8388608U);
}

PBL_TEST(mmc, unaligned_buffer_bounces) {
  uint8_t *buf = &s_odd_buf[1];

  prv_init(&s_wide, &s_wide_disk, 0);

  for (uint32_t i = 0U; i < 10U * SECTOR_SIZE; i++) {
    buf[i] = (uint8_t)(i * 13U);
  }
  pbl_test_assert_eq(pbl_disk_write(&s_wide_disk, 40U, 10U, buf), 0);
  pbl_test_assert_mem_eq(&s_card.data[40U * SECTOR_SIZE], buf, 10U * SECTOR_SIZE);
  pbl_test_assert_eq(s_host.max_blocks_seen, CONFIG_DISK_MMC_BOUNCE_SECTORS);
  pbl_test_assert_eq(s_host.stops, 3U);

  // A read goes to the aligned part of the buffer, but for its last sector
  memset(s_odd_buf, 0, sizeof(s_odd_buf));
  s_host.max_blocks_seen = 0U;
  s_host.requests = 0U;
  pbl_test_assert_eq(pbl_disk_read(&s_wide_disk, 40U, 10U, buf), 0);
  pbl_test_assert_mem_eq(buf, &s_card.data[40U * SECTOR_SIZE], 10U * SECTOR_SIZE);
  pbl_test_assert_eq(s_host.max_blocks_seen, 8U);
  pbl_test_assert_eq(s_host.stops, 4U);
  pbl_test_assert_eq(s_odd_buf[0], 0U);
  pbl_test_assert_eq(buf[10U * SECTOR_SIZE], 0U);
}

PBL_TEST(mmc, card_without_high_speed) {
  s_card.high_speed = false;
  prv_init(&s_wide, &s_wide_disk, 0);

  pbl_test_assert_eq(s_card.bus_width, 4U);
  pbl_test_assert_eq(s_card.switched, false);
  pbl_test_assert_eq(s_host.ios.clock_hz, 25000000U);
}

PBL_TEST(mmc, no_card) {
  struct pbl_disk_info info;

  s_card.present = false;
  prv_init(&s_wide, &s_wide_disk, 0);

  pbl_test_assert_eq(pbl_disk_get_info(&s_wide_disk, &info), -ENXIO);
  pbl_test_assert_eq(pbl_disk_read(&s_wide_disk, 0U, 1U, s_buf), -ENXIO);
  pbl_test_assert_eq(pbl_disk_write(&s_wide_disk, 0U, 1U, s_buf), -ENXIO);
  pbl_test_assert_eq(s_host.ios.power, false);
  pbl_test_assert(fake_work_get_next() == nullptr);
}

PBL_TEST(mmc, no_card_detected_sends_nothing) {
  s_card.present = false;
  s_host.cd = 0;
  prv_init(&s_wide, &s_wide_disk, 0);

  pbl_test_assert_eq(s_host.requests, 0U);
  pbl_test_assert_eq(pbl_disk_read(&s_wide_disk, 0U, 1U, s_buf), -ENXIO);
}

PBL_TEST(mmc, fixed_card_missing_fails_init) {
  s_card.present = false;
  prv_init(&s_fixed, &s_fixed_disk, -ETIMEDOUT);
}

PBL_TEST(mmc, card_inserted_and_removed) {
  struct pbl_disk_info info;

  s_card.present = false;
  s_host.cd = 0;
  prv_init(&s_wide, &s_wide_disk, 0);
  pbl_disk_add_listener(&s_wide_disk, &s_media.listener);

  // Bounces restart the debounce
  s_card.present = true;
  s_host.cd = 1;
  pbl_mmc_detect_change(&s_wide);
  pbl_mmc_detect_change(&s_wide);
  pbl_test_assert_eq(fake_work_timeout_ms(fake_work_get_next()), 200U);
  pbl_test_assert_eq(s_media.inserted, 0U);
  prv_run_work();
  pbl_test_assert_eq(s_media.inserted, 1U);
  pbl_test_assert_eq(pbl_disk_get_info(&s_wide_disk, &info), 0);
  pbl_test_assert_eq(info.sector_count, SECTORS);
  pbl_test_assert_eq(pbl_disk_read(&s_wide_disk, 0U, 1U, s_buf), 0);

  // A change with the card still there is none
  pbl_mmc_detect_change(&s_wide);
  prv_run_work();
  pbl_test_assert_eq(s_media.inserted, 1U);
  pbl_test_assert_eq(s_media.removed, 0U);

  s_card.present = false;
  s_host.cd = 0;
  pbl_mmc_detect_change(&s_wide);
  prv_run_work();
  pbl_test_assert_eq(s_media.removed, 1U);
  pbl_test_assert_eq(s_host.ios.power, false);
  pbl_test_assert_eq(pbl_disk_read(&s_wide_disk, 0U, 1U, s_buf), -ENXIO);

  pbl_disk_remove_listener(&s_wide_disk, &s_media.listener);
  s_card.present = true;
  s_host.cd = 1;
  pbl_mmc_detect_change(&s_wide);
  prv_run_work();
  pbl_test_assert_eq(s_media.inserted, 1U);
  pbl_test_assert_eq(pbl_disk_read(&s_wide_disk, 0U, 1U, s_buf), 0);
}

PBL_TEST(mmc, card_swapped_reports_a_new_medium) {
  prv_init(&s_wide, &s_wide_disk, 0);
  pbl_disk_add_listener(&s_wide_disk, &s_media.listener);

  // Another card is back in its idle state
  s_card.state = CARD_IDLE;
  pbl_mmc_detect_change(&s_wide);
  prv_run_work();
  pbl_test_assert_eq(s_media.removed, 0U);
  pbl_test_assert_eq(s_media.inserted, 1U);
  pbl_test_assert_eq(pbl_disk_read(&s_wide_disk, 0U, 1U, s_buf), 0);
}

PBL_TEST(mmc, blind_host_is_polled) {
  struct pbl_delayed_work *poll;

  s_card.present = false;
  s_card.v2 = false;
  s_card.high_capacity = false;
  prv_init(&s_narrow, &s_narrow_disk, 0);
  pbl_disk_add_listener(&s_narrow_disk, &s_media.listener);

  poll = fake_work_get_next();
  pbl_test_assert(poll != nullptr);
  pbl_test_assert_eq(fake_work_timeout_ms(poll), 1000U);
  fake_work_fire(poll);
  pbl_test_assert_eq(s_media.inserted, 0U);
  pbl_test_assert_eq(s_host.ios.power, false);

  s_card.present = true;
  poll = fake_work_get_next();
  pbl_test_assert_eq(fake_work_timeout_ms(poll), 1000U);
  fake_work_fire(poll);
  pbl_test_assert_eq(s_media.inserted, 1U);
  pbl_test_assert_eq(pbl_disk_read(&s_narrow_disk, 0U, 1U, s_buf), 0);

  s_card.present = false;
  fake_work_fire(fake_work_get_next());
  pbl_test_assert_eq(s_media.removed, 1U);
  pbl_test_assert_eq(pbl_disk_read(&s_narrow_disk, 0U, 1U, s_buf), -ENXIO);
  pbl_test_assert_eq(fake_work_timeout_ms(fake_work_get_next()), 1000U);
}

PBL_TEST(mmc, failed_transfer_looks_for_the_card) {
  prv_init(&s_wide, &s_wide_disk, 0);
  pbl_disk_add_listener(&s_wide_disk, &s_media.listener);

  // Pulled out with the detect unchanged yet
  s_card.present = false;
  pbl_test_assert_eq(pbl_disk_read(&s_wide_disk, 0U, 1U, s_buf), -ETIMEDOUT);
  prv_run_work();
  pbl_test_assert_eq(s_media.removed, 1U);
  pbl_test_assert_eq(pbl_disk_read(&s_wide_disk, 0U, 1U, s_buf), -ENXIO);
}

PBL_TEST(mmc, card_detect_pin) {
  s_card.present = false;
  s_card.v2 = false;
  s_card.high_capacity = false;
  s_cd_pin.level = 0;
  prv_init(&s_pin, &s_pin_disk, 0);
  pbl_disk_add_listener(&s_pin_disk, &s_media.listener);

  pbl_test_assert_eq(s_cd_pin.enabled, true);
  pbl_test_assert_eq(pbl_mmc_get_cd(&s_pin), 0);
  pbl_test_assert_eq(s_host.requests, 0U);

  s_card.present = true;
  s_cd_pin.level = 1;
  s_cd_pin.handler(s_cd_pin.arg);
  pbl_test_assert_eq(pbl_mmc_get_cd(&s_pin), 1);
  pbl_test_assert_eq(fake_work_timeout_ms(fake_work_get_next()), 50U);
  prv_run_work();
  pbl_test_assert_eq(s_media.inserted, 1U);

  s_card.present = false;
  s_cd_pin.level = 0;
  s_cd_pin.handler(s_cd_pin.arg);
  prv_run_work();
  pbl_test_assert_eq(s_media.removed, 1U);
}

PBL_TEST(mmc, card_detect_pin_that_cannot_interrupt_is_polled) {
  struct pbl_mmc_caps caps;

  s_card.present = false;
  s_card.v2 = false;
  s_card.high_capacity = false;
  s_cd_pin.no_irq = true;
  prv_init(&s_pin, &s_pin_disk, 0);
  pbl_disk_add_listener(&s_pin_disk, &s_media.listener);

  pbl_mmc_get_caps(&s_pin, &caps);
  pbl_test_assert_eq(caps.flags, PBL_MMC_CAP_NEEDS_POLL);
  pbl_test_assert_eq(s_cd_pin.enabled, false);
  pbl_test_assert_eq(fake_work_timeout_ms(fake_work_get_next()), 1000U);

  // The pin spares the commands to an empty slot
  fake_work_fire(fake_work_get_next());
  pbl_test_assert_eq(s_host.requests, 0U);

  s_card.present = true;
  s_cd_pin.level = 1;
  fake_work_fire(fake_work_get_next());
  pbl_test_assert_eq(s_media.inserted, 1U);
}

PBL_TEST(mmc, identification_clocks_tried_in_turn) {
  s_card.min_init_fails = 2U;
  prv_init(&s_wide, &s_wide_disk, 0);

  pbl_test_assert_eq(s_card.init_clock_hz, 200000U);
  pbl_test_assert_eq(pbl_disk_read(&s_wide_disk, 0U, 1U, s_buf), 0);
}

PBL_TEST(mmc, host_that_cannot_tell) {
  pbl_test_assert_eq(pbl_mmc_get_cd(&s_narrow), -ENODEV);
  pbl_test_assert_eq(pbl_device_init(&s_narrow.dev), 0);
  pbl_test_assert_eq(pbl_mmc_get_cd(&s_narrow), -ENOSYS);
}

PBL_TEST(mmc, last_block_out_of_range_ignored) {
  prv_init(&s_wide, &s_wide_disk, 0);

  pbl_test_assert_eq(pbl_disk_read(&s_wide_disk, SECTORS - 1U, 1U, s_buf), 0);
  pbl_test_assert_eq(pbl_disk_read(&s_wide_disk, SECTORS - 4U, 4U, s_buf), 0);
}

PBL_TEST(mmc, card_error_fails_write) {
  prv_init(&s_wide, &s_wide_disk, 0);
  s_card.write_protect_from = 10U;

  memset(s_buf, 0xa5, SECTOR_SIZE * 2U);
  pbl_test_assert_eq(pbl_disk_write(&s_wide_disk, 8U, 2U, s_buf), 0);
  pbl_test_assert_eq(pbl_disk_write(&s_wide_disk, 9U, 2U, s_buf), -EIO);
}

static void prv_saver_off(void) {
  s_cd_pin.level = 1;
  prv_init(&s_saver, &s_saver_disk, 0);
  pbl_disk_add_listener(&s_saver_disk, &s_media.listener);
  pbl_test_assert_eq(s_cd_pin.pull, true);
  pbl_test_assert_eq(s_host.ios.power, true);

  pbl_test_assert_eq(fake_work_timeout_ms(fake_work_get_next()), 3000U);
  fake_work_fire(fake_work_get_next());
  pbl_test_assert_eq(s_host.ios.power, false);
  pbl_test_assert_eq(s_cd_pin.pull, false);
  pbl_test_assert_eq(s_cd_pin.enabled, false);
}

PBL_TEST(mmc, idle_card_powered_off_until_used) {
  struct pbl_disk_info info;
  uint32_t requests;

  prv_saver_off();
  requests = s_host.requests;

  // Looking at the pin takes no commands
  fake_work_fire(fake_work_get_next());
  pbl_test_assert_eq(s_host.requests, requests);
  pbl_test_assert_eq(s_host.ios.power, false);
  pbl_test_assert_eq(s_cd_pin.pull, false);
  pbl_test_assert_eq(pbl_disk_get_info(&s_saver_disk, &info), 0);
  pbl_test_assert_eq(info.sector_count, SECTORS);

  pbl_test_assert_eq(pbl_disk_read(&s_saver_disk, 0U, 1U, s_buf), 0);
  pbl_test_assert_eq(s_host.ios.power, true);
  pbl_test_assert_eq(s_cd_pin.pull, true);
  pbl_test_assert_eq(s_cd_pin.enabled, true);
  pbl_test_assert_eq(s_media.inserted + s_media.removed, 0U);
}

PBL_TEST(mmc, card_removed_while_off) {
  prv_saver_off();

  s_card.present = false;
  s_cd_pin.level = 0;
  fake_work_fire(fake_work_get_next());
  pbl_test_assert_eq(s_media.removed, 1U);
  pbl_test_assert_eq(s_cd_pin.pull, true);
  pbl_test_assert_eq(s_cd_pin.enabled, true);
  pbl_test_assert_eq(pbl_disk_read(&s_saver_disk, 0U, 1U, s_buf), -ENXIO);
}

PBL_TEST(mmc, card_swapped_while_off) {
  prv_saver_off();

  s_card.serial = 1U;
  pbl_test_assert_eq(pbl_disk_write(&s_saver_disk, 0U, 1U, s_buf), -ENXIO);
  prv_run_work();
  pbl_test_assert_eq(s_media.inserted, 1U);
  pbl_test_assert_eq(pbl_disk_read(&s_saver_disk, 0U, 1U, s_buf), 0);
}

PBL_TEST(mmc, card_that_does_not_wake) {
  prv_saver_off();

  s_card.present = false;
  pbl_test_assert_eq(pbl_disk_read(&s_saver_disk, 0U, 1U, s_buf), -ETIMEDOUT);
  prv_run_work();
  pbl_test_assert_eq(s_media.removed, 1U);
}
