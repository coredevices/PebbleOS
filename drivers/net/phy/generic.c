/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/net/phy/generic.h>
#include <pbl/kernel/delay.h>
#include <pbl/logging/logging.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>

PBL_LOG_MODULE_DEFINE(driver_net_phy_generic, CONFIG_DRIVER_NET_PHY_LOG_LEVEL);

#define MII_BMCR           0x00U
#define MII_BMCR_RESET     PBL_BIT(15)
#define MII_BMCR_ANENABLE  PBL_BIT(12)
#define MII_BMCR_PDOWN     PBL_BIT(11)
#define MII_BMCR_ANRESTART PBL_BIT(9)

#define MII_BMSR              0x01U
#define MII_BMSR_100FULL      PBL_BIT(14)
#define MII_BMSR_100HALF      PBL_BIT(13)
#define MII_BMSR_10FULL       PBL_BIT(12)
#define MII_BMSR_10HALF       PBL_BIT(11)
#define MII_BMSR_ANEGCOMPLETE PBL_BIT(5)
#define MII_BMSR_ANEGCAPABLE  PBL_BIT(3)
#define MII_BMSR_LSTATUS      PBL_BIT(2)

#define MII_PHYSID1 0x02U
#define MII_PHYSID2 0x03U

#define MII_ADVERTISE   0x04U
#define MII_LPA         0x05U
#define MII_ADV_100FULL PBL_BIT(8)
#define MII_ADV_100HALF PBL_BIT(7)
#define MII_ADV_10FULL  PBL_BIT(6)
#define MII_ADV_10HALF  PBL_BIT(5)
#define MII_ADV_CSMA    0x0001U

#define RESET_POLL_MS    10U
#define RESET_TIMEOUT_MS 500U

static const struct pbl_net_phy_generic *prv_from_phy(const struct pbl_net_phy *phy) {
  return PBL_CONTAINER_OF(phy, const struct pbl_net_phy_generic, phy);
}

static int prv_read(const struct pbl_net_phy_generic *gen, uint8_t reg, uint16_t *val) {
  return pbl_mdio_read(gen->mdio, gen->addr, reg, val);
}

static int prv_write(const struct pbl_net_phy_generic *gen, uint8_t reg, uint16_t val) {
  return pbl_mdio_write(gen->mdio, gen->addr, reg, val);
}

static uint32_t prv_caps_from_bmsr(uint16_t bmsr) {
  uint32_t caps = 0U;

  if ((bmsr & MII_BMSR_10HALF) != 0U) {
    caps |= PBL_NET_PHY_ADV_10_HALF;
  }
  if ((bmsr & MII_BMSR_10FULL) != 0U) {
    caps |= PBL_NET_PHY_ADV_10_FULL;
  }
  if ((bmsr & MII_BMSR_100HALF) != 0U) {
    caps |= PBL_NET_PHY_ADV_100_HALF;
  }
  if ((bmsr & MII_BMSR_100FULL) != 0U) {
    caps |= PBL_NET_PHY_ADV_100_FULL;
  }

  return caps;
}

static uint16_t prv_adv_from_modes(uint32_t modes) {
  uint16_t adv = MII_ADV_CSMA;

  if ((modes & PBL_NET_PHY_ADV_10_HALF) != 0U) {
    adv |= MII_ADV_10HALF;
  }
  if ((modes & PBL_NET_PHY_ADV_10_FULL) != 0U) {
    adv |= MII_ADV_10FULL;
  }
  if ((modes & PBL_NET_PHY_ADV_100_HALF) != 0U) {
    adv |= MII_ADV_100HALF;
  }
  if ((modes & PBL_NET_PHY_ADV_100_FULL) != 0U) {
    adv |= MII_ADV_100FULL;
  }

  return adv;
}

static int prv_reset(const struct pbl_net_phy_generic *gen) {
  uint16_t bmcr;
  int ret;

  ret = prv_write(gen, MII_BMCR, MII_BMCR_RESET);
  if (ret != 0) {
    return ret;
  }

  for (uint32_t ms = 0U; ms <= RESET_TIMEOUT_MS; ms += RESET_POLL_MS) {
    pbl_sleep_ms(RESET_POLL_MS);

    ret = prv_read(gen, MII_BMCR, &bmcr);
    if (ret != 0) {
      return ret;
    }

    if ((bmcr & MII_BMCR_RESET) == 0U) {
      return 0;
    }
  }

  return -ETIMEDOUT;
}

static int prv_init(const struct pbl_net_phy *phy) {
  const struct pbl_net_phy_generic *gen = prv_from_phy(phy);
  uint16_t id1, id2, bmsr;
  int ret;

  ret = prv_read(gen, MII_PHYSID1, &id1);
  if (ret != 0) {
    return ret;
  }

  ret = prv_read(gen, MII_PHYSID2, &id2);
  if (ret != 0) {
    return ret;
  }

  // An empty address reads all ones, as the bus pull-up leaves it
  if ((id1 == 0xFFFFU && id2 == 0xFFFFU) || (id1 == 0U && id2 == 0U)) {
    return -ENODEV;
  }

  PBL_LOG_DBG("PHY ID 0x%04X%04X at %u", id1, id2, gen->addr);

  ret = prv_reset(gen);
  if (ret != 0) {
    return ret;
  }

  ret = prv_read(gen, MII_BMSR, &bmsr);
  if (ret != 0) {
    return ret;
  }

  gen->state->caps = prv_caps_from_bmsr(bmsr);
  if ((bmsr & MII_BMSR_ANEGCAPABLE) == 0U || gen->state->caps == 0U) {
    return -ENOTSUP;
  }

  return 0;
}

static int prv_start(const struct pbl_net_phy *phy, uint32_t adv) {
  const struct pbl_net_phy_generic *gen = prv_from_phy(phy);
  uint32_t modes = adv & gen->state->caps;
  int ret;

  if (modes == 0U) {
    return -EINVAL;
  }

  ret = prv_write(gen, MII_BMCR, 0U);
  if (ret != 0) {
    return ret;
  }

  ret = prv_write(gen, MII_ADVERTISE, prv_adv_from_modes(modes));
  if (ret != 0) {
    return ret;
  }

  return prv_write(gen, MII_BMCR, MII_BMCR_ANENABLE | MII_BMCR_ANRESTART);
}

static int prv_stop(const struct pbl_net_phy *phy) {
  return prv_write(prv_from_phy(phy), MII_BMCR, MII_BMCR_PDOWN);
}

static int prv_get_link(const struct pbl_net_phy *phy, struct pbl_net_phy_link *link) {
  const struct pbl_net_phy_generic *gen = prv_from_phy(phy);
  uint16_t bmsr, adv, lpa, common;
  int ret;

  // The link status bit latches low: the first read clears a past loss
  ret = prv_read(gen, MII_BMSR, &bmsr);
  if (ret != 0) {
    return ret;
  }

  ret = prv_read(gen, MII_BMSR, &bmsr);
  if (ret != 0) {
    return ret;
  }

  *link = (struct pbl_net_phy_link){0};

  if ((bmsr & MII_BMSR_LSTATUS) == 0U || (bmsr & MII_BMSR_ANEGCOMPLETE) == 0U) {
    return 0;
  }

  ret = prv_read(gen, MII_ADVERTISE, &adv);
  if (ret != 0) {
    return ret;
  }

  ret = prv_read(gen, MII_LPA, &lpa);
  if (ret != 0) {
    return ret;
  }

  common = adv & lpa;

  if ((common & MII_ADV_100FULL) != 0U) {
    *link =
        (struct pbl_net_phy_link){.up = true, .full_duplex = true, .speed = PBL_NET_PHY_SPEED_100};
  } else if ((common & MII_ADV_100HALF) != 0U) {
    *link = (struct pbl_net_phy_link){.up = true, .speed = PBL_NET_PHY_SPEED_100};
  } else if ((common & MII_ADV_10FULL) != 0U) {
    *link =
        (struct pbl_net_phy_link){.up = true, .full_duplex = true, .speed = PBL_NET_PHY_SPEED_10};
  } else if ((common & MII_ADV_10HALF) != 0U) {
    *link = (struct pbl_net_phy_link){.up = true, .speed = PBL_NET_PHY_SPEED_10};
  }

  return 0;
}

const struct pbl_net_phy_ops pbl_net_phy_generic_ops = {
  .init = prv_init,
  .start = prv_start,
  .stop = prv_stop,
  .get_link = prv_get_link,
};

#include PBL_DT_INSTANCES(ethernet_phy_ieee802_3_c22)
