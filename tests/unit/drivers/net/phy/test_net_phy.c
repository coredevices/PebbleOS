/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "fake_work.h"

#include <errno.h>
#include <string.h>

#include <pbl/drivers/net/mdio.h>
#include <pbl/drivers/net/phy.h>
#include <pbl/drivers/net/phy/generic.h>

#include <clar.h>

#define PHY_ADDR 1U

#define BMCR   0x00U
#define BMSR   0x01U
#define ANAR   0x04U
#define ANLPAR 0x05U

#define BMCR_RESET     0x8000U
#define BMCR_ANENABLE  0x1000U
#define BMCR_PDOWN     0x0800U
#define BMCR_ANRESTART 0x0200U

#define BMSR_CAPS         0x7809U
#define BMSR_ANEGCOMPLETE 0x0020U
#define BMSR_LSTATUS      0x0004U

#define ADV_ALL     0x01E1U
#define ADV_100FULL 0x0100U
#define ADV_10HALF  0x0020U

static uint16_t s_regs[PBL_MDIO_NUM_REGS];
static bool s_reset_stuck;
static bool s_link_latched_low;
static int s_read_ret;
static int s_num_reports;
static struct pbl_net_phy_link s_last_link;

static int prv_mdio_read(const struct pbl_mdio *mdio, uint8_t addr, uint8_t reg, uint16_t *val) {
  if (s_read_ret != 0) {
    return s_read_ret;
  }

  if (addr != PHY_ADDR) {
    *val = 0xFFFFU;
    return 0;
  }

  *val = s_regs[reg];

  if (reg == BMSR && s_link_latched_low) {
    *val &= (uint16_t)~BMSR_LSTATUS;
    s_link_latched_low = false;
  }

  return 0;
}

static int prv_mdio_write(const struct pbl_mdio *mdio, uint8_t addr, uint8_t reg, uint16_t val) {
  cl_assert_equal_i(addr, PHY_ADDR);

  if (reg == BMCR && (val & BMCR_RESET) != 0U && !s_reset_stuck) {
    val &= (uint16_t)~BMCR_RESET;
  }

  if (reg != BMSR) {
    s_regs[reg] = val;
  }

  return 0;
}

static const struct pbl_mdio_ops s_mdio_ops = {
  .read = prv_mdio_read,
  .write = prv_mdio_write,
};

PBL_MDIO_STATE_DEFINE(s_mdio);
static const struct pbl_mdio s_mdio = PBL_MDIO_INIT(s_mdio, "mdio", nullptr, &s_mdio_ops);

PBL_NET_PHY_GENERIC_DEFINE(s_phy, &s_mdio, PHY_ADDR);
PBL_NET_PHY_GENERIC_DEFINE(s_absent, &s_mdio, PHY_ADDR + 1U);

static void prv_link_changed(const struct pbl_net_phy *phy, const struct pbl_net_phy_link *link,
                             struct pbl_net_phy_listener *listener) {
  s_num_reports++;
  s_last_link = *link;
}

static struct pbl_net_phy_listener s_listener = {.link_changed = prv_link_changed};

static void prv_set_link(bool up, uint16_t lpa) {
  s_regs[BMSR] = BMSR_CAPS | (up ? (BMSR_LSTATUS | BMSR_ANEGCOMPLETE) : 0U);
  s_regs[ANLPAR] = lpa;
}

static void prv_poll(void) {
  struct pbl_delayed_work *next = fake_work_get_next();

  cl_assert(next != nullptr);
  cl_assert_equal_i(fake_work_timeout_ms(next), 1000);
  fake_work_fire(next);
}

void test_net_phy__initialize(void) {
  memset(s_regs, 0, sizeof(s_regs));
  s_regs[0x02] = 0x0007U;
  s_regs[0x03] = 0xC131U;
  s_regs[BMSR] = BMSR_CAPS;
  s_reset_stuck = false;
  s_link_latched_low = false;
  s_read_ret = 0;
  s_num_reports = 0;
  s_last_link = (struct pbl_net_phy_link){0};

  if (!pbl_device_is_ready(&s_phy.dev)) {
    cl_assert_equal_i(pbl_device_init(&s_phy.dev), 0);
    pbl_net_phy_add_listener(&s_phy, &s_listener);
  }
  cl_assert_equal_i(s_phy_inst.phy.ops->init(&s_phy), 0);
}

void test_net_phy__cleanup(void) {
  (void)pbl_net_phy_stop(&s_phy);
  while (fake_work_get_next() != nullptr) {
    prv_fake_work_remove(fake_work_get_next());
  }
}

void test_net_phy__mdio_range(void) {
  uint16_t val;

  cl_assert_equal_i(pbl_mdio_read(&s_mdio, PBL_MDIO_NUM_ADDRS, 0U, &val), -EINVAL);
  cl_assert_equal_i(pbl_mdio_read(&s_mdio, 0U, PBL_MDIO_NUM_REGS, &val), -EINVAL);
  cl_assert_equal_i(pbl_mdio_write(&s_mdio, PBL_MDIO_NUM_ADDRS, 0U, 0U), -EINVAL);
  cl_assert_equal_i(pbl_mdio_write(&s_mdio, 0U, PBL_MDIO_NUM_REGS, 0U), -EINVAL);
}

void test_net_phy__init_leaves_phy_running(void) {
  cl_assert_equal_i(s_regs[BMCR] & BMCR_PDOWN, 0);
}

void test_net_phy__absent(void) {
  cl_assert_equal_i(pbl_device_init(&s_absent.dev), -ENODEV);
}

void test_net_phy__reset_timeout(void) {
  s_reset_stuck = true;
  cl_assert_equal_i(s_phy_inst.phy.ops->init(&s_phy), -ETIMEDOUT);
}

void test_net_phy__start_advertises_supported_modes(void) {
  s_regs[BMSR] = 0x6009U;
  cl_assert_equal_i(s_phy_inst.phy.ops->init(&s_phy), 0);

  cl_assert_equal_i(pbl_net_phy_start(&s_phy, PBL_NET_PHY_ADV_ALL), 0);
  cl_assert_equal_i(s_regs[ANAR], 0x0181U);
  cl_assert_equal_i(s_regs[BMCR], BMCR_ANENABLE | BMCR_ANRESTART);
}

void test_net_phy__start_errors(void) {
  cl_assert_equal_i(pbl_net_phy_start(&s_phy, 0U), -EINVAL);
  cl_assert_equal_i(pbl_net_phy_start(&s_phy, PBL_BIT(31)), -EINVAL);

  s_regs[BMSR] = 0x6009U;
  cl_assert_equal_i(s_phy_inst.phy.ops->init(&s_phy), 0);
  cl_assert_equal_i(pbl_net_phy_start(&s_phy, PBL_NET_PHY_ADV_10_HALF), -EINVAL);
  cl_assert(fake_work_get_next() == nullptr);

  cl_assert_equal_i(pbl_net_phy_start(&s_phy, PBL_NET_PHY_ADV_ALL), 0);
  cl_assert_equal_i(pbl_net_phy_start(&s_phy, PBL_NET_PHY_ADV_ALL), -EALREADY);
}

void test_net_phy__link_up_reported_once(void) {
  struct pbl_net_phy_link link;

  cl_assert_equal_i(pbl_net_phy_start(&s_phy, PBL_NET_PHY_ADV_ALL), 0);
  cl_assert_equal_i(s_regs[ANAR], ADV_ALL);

  prv_poll();
  cl_assert_equal_i(s_num_reports, 0);

  prv_set_link(true, ADV_ALL);
  prv_poll();
  cl_assert_equal_i(s_num_reports, 1);
  cl_assert(s_last_link.up);
  cl_assert(s_last_link.full_duplex);
  cl_assert_equal_i(s_last_link.speed, PBL_NET_PHY_SPEED_100);

  pbl_net_phy_get_link(&s_phy, &link);
  cl_assert(link.up);

  prv_poll();
  cl_assert_equal_i(s_num_reports, 1);
}

void test_net_phy__link_resolves_common_mode(void) {
  cl_assert_equal_i(pbl_net_phy_start(&s_phy, PBL_NET_PHY_ADV_ALL), 0);

  prv_set_link(true, 0x0001U | ADV_10HALF);
  prv_poll();
  cl_assert_equal_i(s_num_reports, 1);
  cl_assert(s_last_link.up);
  cl_assert(!s_last_link.full_duplex);
  cl_assert_equal_i(s_last_link.speed, PBL_NET_PHY_SPEED_10);
}

void test_net_phy__no_common_mode_is_no_link(void) {
  cl_assert_equal_i(pbl_net_phy_start(&s_phy, PBL_NET_PHY_ADV_100_FULL), 0);

  prv_set_link(true, 0x0001U | ADV_10HALF);
  prv_poll();
  cl_assert_equal_i(s_num_reports, 0);
}

void test_net_phy__latched_loss_ignored_once_recovered(void) {
  cl_assert_equal_i(pbl_net_phy_start(&s_phy, PBL_NET_PHY_ADV_ALL), 0);

  prv_set_link(true, ADV_ALL);
  s_link_latched_low = true;
  prv_poll();
  cl_assert_equal_i(s_num_reports, 1);
  cl_assert(s_last_link.up);
}

void test_net_phy__link_down_reported(void) {
  cl_assert_equal_i(pbl_net_phy_start(&s_phy, PBL_NET_PHY_ADV_ALL), 0);

  prv_set_link(true, ADV_100FULL);
  prv_poll();
  prv_set_link(false, 0U);
  prv_poll();
  cl_assert_equal_i(s_num_reports, 2);
  cl_assert(!s_last_link.up);
}

void test_net_phy__read_error_keeps_state_and_polling(void) {
  cl_assert_equal_i(pbl_net_phy_start(&s_phy, PBL_NET_PHY_ADV_ALL), 0);

  prv_set_link(true, ADV_ALL);
  prv_poll();

  s_read_ret = -EIO;
  prv_poll();
  cl_assert_equal_i(s_num_reports, 1);
  cl_assert(s_last_link.up);

  s_read_ret = 0;
  prv_poll();
  cl_assert_equal_i(s_num_reports, 1);
}

void test_net_phy__stop_reports_down_and_powers_down(void) {
  cl_assert_equal_i(pbl_net_phy_start(&s_phy, PBL_NET_PHY_ADV_ALL), 0);

  prv_set_link(true, ADV_ALL);
  prv_poll();

  cl_assert_equal_i(pbl_net_phy_stop(&s_phy), 0);
  cl_assert_equal_i(s_num_reports, 2);
  cl_assert(!s_last_link.up);
  cl_assert_equal_i(s_regs[BMCR], BMCR_PDOWN);
  cl_assert(fake_work_get_next() == nullptr);
  cl_assert_equal_i(pbl_net_phy_stop(&s_phy), -EALREADY);
}

void test_net_phy__stop_without_link_reports_nothing(void) {
  cl_assert_equal_i(pbl_net_phy_start(&s_phy, PBL_NET_PHY_ADV_ALL), 0);
  cl_assert_equal_i(pbl_net_phy_stop(&s_phy), 0);
  cl_assert_equal_i(s_num_reports, 0);
}

void test_net_phy__poll_racing_stop_does_nothing(void) {
  struct pbl_delayed_work *poll;

  cl_assert_equal_i(pbl_net_phy_start(&s_phy, PBL_NET_PHY_ADV_ALL), 0);
  poll = fake_work_get_next();
  cl_assert_equal_i(pbl_net_phy_stop(&s_phy), 0);

  prv_set_link(true, ADV_ALL);
  poll->work.armed = true;
  fake_work_fire(poll);
  cl_assert_equal_i(s_num_reports, 0);
  cl_assert(fake_work_get_next() == nullptr);
}
