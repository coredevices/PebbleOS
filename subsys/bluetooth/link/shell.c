/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/bluetooth/link.h>
#include <pbl/shell/shell.h>
#include <pbl/util/size.h>

/* Connects to the peer to go back to, as the device does by itself. */
static int prv_cmd_connect(const struct pbl_shell *sh, size_t argc, char **argv) {
  const int ret = pbl_bt_link_connect(nullptr);

  if (ret == -ENOENT) {
    pbl_shell_error(sh, "no peer connected so far");
  }

  return ret;
}

static int prv_cmd_disconnect(const struct pbl_shell *sh, size_t argc, char **argv) {
  return pbl_bt_link_disconnect(nullptr);
}

static int prv_cmd_discoverable(const struct pbl_shell *sh, size_t argc, char **argv) {
  return pbl_bt_link_set_discoverable(strcmp(argv[0], "on") == 0);
}

static void prv_print(const struct pbl_shell *sh, const struct pbl_bt_link_status *status) {
  pbl_shell_print(sh, "%02x:%02x:%02x:%02x:%02x:%02x: %s%s%s%s", status->addr[5], status->addr[4],
                  status->addr[3], status->addr[2], status->addr[1], status->addr[0],
                  status->up ? "connected" : "disconnected", status->encrypted ? ", encrypted" : "",
                  status->sniff ? ", sniff" : "", status->reconnecting ? ", reconnecting" : "");
}

static int prv_cmd_status(const struct pbl_shell *sh, size_t argc, char **argv) {
  uint8_t peers[CONFIG_NIMBLE_BLE_BREDR_MAX_CONNECTIONS][PBL_BT_LINK_ADDR_LEN];
  const size_t count = pbl_bt_link_get_peers(peers, PBL_ARRAY_SIZE(peers));
  struct pbl_bt_link_status status;

  pbl_shell_print(sh, "%sdiscoverable", pbl_bt_link_is_discoverable() ? "" : "not ");
  for (size_t i = 0U; i < count; i++) {
    if (pbl_bt_link_get_status(peers[i], &status) == 0) {
      prv_print(sh, &status);
    }
  }
  /* The peer to go back to, when there is neither a link nor an attempt */
  if (count == 0U && pbl_bt_link_get_status(nullptr, &status) == 0) {
    prv_print(sh, &status);
  }

  return 0;
}

static const struct pbl_shell_cmd s_discoverable_cmds[] = {
  PBL_SHELL_CMD(off, nullptr, "Stop letting peers find the device", prv_cmd_discoverable),
  PBL_SHELL_CMD(on, nullptr, "Let peers find the device and pair over Classic, for a while",
                prv_cmd_discoverable),
  PBL_SHELL_SUBCMD_SET_END,
};

static const struct pbl_shell_cmd s_cmds[] = {
  PBL_SHELL_CMD(connect, nullptr, "Connect to the peer to go back to", prv_cmd_connect),
  PBL_SHELL_CMD(disconnect, nullptr, "Disconnect from every peer", prv_cmd_disconnect),
  PBL_SHELL_CMD(discoverable, s_discoverable_cmds, "Let peers pair over Classic, or not", nullptr),
  PBL_SHELL_CMD(status, nullptr, "Show the links and their peers", prv_cmd_status),
  PBL_SHELL_SUBCMD_SET_END,
};

PBL_SHELL_SUBCMD_ADD(sub_bt, link, s_cmds, "Classic link to the peer", nullptr, 0, 0);
