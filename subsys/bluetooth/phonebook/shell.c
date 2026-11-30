/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/bluetooth/phonebook.h>
#include <pbl/shell/shell.h>

/* What the peer answers later comes as an event, which the application shows */

static int prv_cmd_entries(const struct pbl_shell *sh, size_t argc, char **argv) {
  const int ret = pbl_bt_phonebook_entries(argc > 1U ? argv[1] : "pb");

  if (ret == -ENOTCONN) {
    pbl_shell_error(sh, "contacts not connected");
  }

  return ret;
}

static int prv_cmd_lookup(const struct pbl_shell *sh, size_t argc, char **argv) {
  char name[PBL_BT_PHONEBOOK_NAME_MAX + 1U];
  const int ret = pbl_bt_phonebook_lookup(nullptr, argv[1], name, sizeof(name), true);

  if (ret == 0) {
    pbl_shell_print(sh, "contact \"%s\"", name);
  } else if (ret == -ENOENT) {
    pbl_shell_error(sh, "not a number: %s", argv[1]);
    return ret;
  }

  return 0;
}

static int prv_cmd_clear(const struct pbl_shell *sh, size_t argc, char **argv) {
  const int ret = pbl_bt_phonebook_clear(nullptr);

  if (ret != 0) {
    pbl_shell_error(sh, "removing the copies failed (%d)", ret);
  }

  return ret;
}

static int prv_cmd_status(const struct pbl_shell *sh, size_t argc, char **argv) {
  struct pbl_bt_phonebook_status status;

  pbl_bt_phonebook_get_status(&status);
  pbl_shell_print(sh, "contacts: phone book %s, %u numbers kept",
                  status.connected ? "connected" : "disconnected", status.numbers);

  return 0;
}

static int prv_cmd_sync(const struct pbl_shell *sh, size_t argc, char **argv) {
  const int ret = pbl_bt_phonebook_sync();

  if (ret == -ENOTCONN) {
    pbl_shell_error(sh, "contacts not connected");
  }

  return ret;
}

static const struct pbl_shell_cmd s_cmds[] = {
  PBL_SHELL_CMD(clear, nullptr, "Remove the copies of the contacts", prv_cmd_clear),
  PBL_SHELL_CMD_ARG(entries, nullptr,
                    "Show how many entries a phone book has: entries [pb|ich|och|mch|cch]",
                    prv_cmd_entries, 1, 1),
  PBL_SHELL_CMD_ARG(lookup, nullptr, "Find the contact of a number: lookup <number>",
                    prv_cmd_lookup, 2, 0),
  PBL_SHELL_CMD(status, nullptr, "Show the connection and the numbers kept", prv_cmd_status),
  PBL_SHELL_CMD(sync, nullptr, "Copy the contacts of the peer again", prv_cmd_sync),
  PBL_SHELL_SUBCMD_SET_END,
};

PBL_SHELL_SUBCMD_ADD(sub_bt, phonebook, s_cmds, "Phone book of the peer", nullptr, 0, 0);
