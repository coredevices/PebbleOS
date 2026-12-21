/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <pbl/drivers/net/wifi.h>

/**
 * @defgroup drivers_wifi_nl80211 nl80211
 * @ingroup drivers_wifi
 * @brief @ref drivers_wifi controller of a native build, on a Linux wireless interface.
 *
 * The interface is given with the @c -w option and is driven over nl80211, the kernel joining
 * the access point the user picked, as a controller would. A radio of the @c mac80211_hwsim
 * module talks to the other radios of the same network namespace, on which @c hostapd plays the
 * access points.
 * @{
 */

/** @cond INTERNAL_HIDDEN */
extern const struct pbl_wifi pbl_wifi_nl80211;
/** @endcond */

/** @brief The nl80211 Wi-Fi controller. */
#define NL80211_WIFI (&pbl_wifi_nl80211)

/** @} */
