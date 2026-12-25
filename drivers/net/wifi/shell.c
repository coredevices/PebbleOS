/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/drivers/net/wifi.h>
#include <pbl/kernel/print.h>
#include <pbl/shell/shell.h>

#define IE_SSID 0U

static const char *const s_security[] = {
  [PBL_WIFI_SECURITY_OPEN] = "open",     [PBL_WIFI_SECURITY_OWE] = "owe",
  [PBL_WIFI_SECURITY_WEP] = "wep",       [PBL_WIFI_SECURITY_WPA_PSK] = "wpa",
  [PBL_WIFI_SECURITY_WPA2_PSK] = "wpa2", [PBL_WIFI_SECURITY_WPA2_WPA3] = "wpa2/3",
  [PBL_WIFI_SECURITY_WPA3_SAE] = "wpa3", [PBL_WIFI_SECURITY_ENTERPRISE] = "eap",
  [PBL_WIFI_SECURITY_UNKNOWN] = "?",
};

static void prv_scan_result(const struct pbl_wifi *wifi, const struct pbl_wifi_bss *bss,
                            void *arg) {
  char ssid[PBL_WIFI_SSID_MAX + 1U] = "";
  const uint8_t *ie;
  size_t len;

  ie = pbl_wifi_find_ie(bss->ies, bss->ies_len, IE_SSID, &len);
  if (ie != nullptr && len <= PBL_WIFI_SSID_MAX) {
    memcpy(ssid, ie, len);
    ssid[len] = '\0';
  }

  pbl_print("%02x:%02x:%02x:%02x:%02x:%02x %u MHz %d dBm %s %s\n", bss->bssid[0], bss->bssid[1],
            bss->bssid[2], bss->bssid[3], bss->bssid[4], bss->bssid[5], bss->freq_mhz,
            bss->rssi_dbm, s_security[pbl_wifi_get_security(bss)], ssid);
}

static void prv_scan_done(const struct pbl_wifi *wifi, int status, void *arg) {
  pbl_print("scan done (%d)\n", status);
}

static void prv_connected(const struct pbl_wifi *wifi, const struct pbl_wifi_connect_result *result,
                          void *arg) {
  const uint8_t *bssid = result->bssid;

  if (result->status != 0U) {
    pbl_print("connection failed, status %u\n", result->status);
    return;
  }

  pbl_print("connected to %02x:%02x:%02x:%02x:%02x:%02x, %u MHz\n", bssid[0], bssid[1], bssid[2],
            bssid[3], bssid[4], bssid[5], result->freq_mhz);
}

static void prv_disconnected(const struct pbl_wifi *wifi, uint16_t reason, void *arg) {
  pbl_print("disconnected, reason %u\n", reason);
}

static const struct pbl_wifi_callbacks s_callbacks = {
  .scan_result = prv_scan_result,
  .scan_done = prv_scan_done,
  .connected = prv_connected,
  .disconnected = prv_disconnected,
};

static int prv_result(const struct pbl_shell *sh, int ret) {
  if (ret != 0) {
    pbl_shell_error(sh, "failed (%d)", ret);
  }

  return ret;
}

static int prv_cmd_start(const struct pbl_shell *sh, size_t argc, char **argv) {
  uint8_t addr[PBL_WIFI_ADDR_LEN];
  int ret;

  ret = pbl_wifi_set_callbacks(WIFI, &s_callbacks, nullptr);
  if (ret != 0) {
    return prv_result(sh, ret);
  }

  ret = pbl_wifi_start(WIFI);
  if (ret != 0) {
    return prv_result(sh, ret);
  }

  ret = pbl_wifi_get_addr(WIFI, addr);
  if (ret != 0) {
    return prv_result(sh, ret);
  }

  pbl_shell_print(sh, "address %02x:%02x:%02x:%02x:%02x:%02x", addr[0], addr[1], addr[2], addr[3],
                  addr[4], addr[5]);

  return 0;
}

static int prv_cmd_stop(const struct pbl_shell *sh, size_t argc, char **argv) {
  return prv_result(sh, pbl_wifi_stop(WIFI));
}

static int prv_cmd_scan(const struct pbl_shell *sh, size_t argc, char **argv) {
  struct pbl_wifi_scan_params params = {0};

  if (argc > 1U) {
    params.ssid = (const uint8_t *)argv[1];
    params.ssid_len = strlen(argv[1]);
  }

  return prv_result(sh, pbl_wifi_scan(WIFI, &params));
}

static int prv_cmd_connect(const struct pbl_shell *sh, size_t argc, char **argv) {
  struct pbl_wifi_connect_params params = {
    .ssid = (const uint8_t *)argv[1],
    .ssid_len = strlen(argv[1]),
  };

  return prv_result(sh, pbl_wifi_connect(WIFI, &params));
}

static int prv_cmd_disconnect(const struct pbl_shell *sh, size_t argc, char **argv) {
  return prv_result(sh, pbl_wifi_disconnect(WIFI, 3U));
}

static int prv_cmd_ps(const struct pbl_shell *sh, size_t argc, char **argv) {
  bool enable = strcmp(argv[1], "on") == 0;

  if (!enable && strcmp(argv[1], "off") != 0) {
    pbl_shell_error(sh, "on or off");
    return -EINVAL;
  }

  return prv_result(sh, pbl_wifi_set_power_save(WIFI, enable));
}

static int prv_cmd_link(const struct pbl_shell *sh, size_t argc, char **argv) {
  struct pbl_wifi_link link;
  int ret;

  ret = pbl_wifi_get_link(WIFI, &link);
  if (ret != 0) {
    return prv_result(sh, ret);
  }

  pbl_shell_print(sh, "%d dBm, %u kbit/s", link.rssi_dbm, (unsigned int)link.tx_rate_kbps);

  return 0;
}

static int prv_cmd_channels(const struct pbl_shell *sh, size_t argc, char **argv) {
  struct pbl_wifi_chan chans[PBL_WIFI_CHANS_MAX];
  char country[3];
  size_t num;

  if (argc > 1U) {
    int ret = pbl_wifi_set_country(WIFI, argv[1]);

    if (ret != 0) {
      return prv_result(sh, ret);
    }
  }

  pbl_wifi_get_country(WIFI, country);
  num = pbl_wifi_get_channels(WIFI, chans);
  pbl_shell_print(sh, "country %s", country);
  for (size_t i = 0U; i < num; i++) {
    pbl_shell_print(sh, "%u MHz %u dBm%s", chans[i].freq_mhz, chans[i].power_dbm,
                    chans[i].passive ? " passive" : "");
  }

  return 0;
}

static const struct pbl_shell_cmd sub_wifi[] = {
  PBL_SHELL_CMD_ARG(start, nullptr, "Start the controller", prv_cmd_start, 1, 0),
  PBL_SHELL_CMD_ARG(stop, nullptr, "Stop the controller", prv_cmd_stop, 1, 0),
  PBL_SHELL_CMD_ARG(scan, nullptr, "Scan for networks [ssid]", prv_cmd_scan, 1, 1),
  PBL_SHELL_CMD_ARG(connect, nullptr, "Join an open network <ssid>", prv_cmd_connect, 2, 0),
  PBL_SHELL_CMD_ARG(disconnect, nullptr, "Leave the network", prv_cmd_disconnect, 1, 0),
  PBL_SHELL_CMD_ARG(ps, nullptr, "Let the radio sleep between beacons: <on|off>", prv_cmd_ps, 2, 0),
  PBL_SHELL_CMD_ARG(link, nullptr, "Print the signal strength and rate of the connection",
                    prv_cmd_link, 1, 0),
  PBL_SHELL_CMD_ARG(channels, nullptr, "Print the channels of the country, or set it: [code]",
                    prv_cmd_channels, 1, 1),
  PBL_SHELL_SUBCMD_SET_END,
};

PBL_SHELL_CMD_REGISTER(wifi, sub_wifi, "Wi-Fi controller", nullptr);
