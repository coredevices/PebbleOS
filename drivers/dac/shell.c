/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>

#include <pbl/drivers/dac/driver.h>
#include <pbl/shell/shell.h>
#include <pbl/util/misc.h>

static int prv_cmd_list(const struct pbl_shell *sh, size_t argc, char **argv) {
  const struct pbl_device *dev;

  PBL_DEVICE_CLASS_FOREACH(&pbl_dac_class, dev) {
    const struct pbl_dac *dac = PBL_CONTAINER_OF(dev, const struct pbl_dac, dev);

    pbl_shell_print(sh, "%s: %u channels%s", pbl_device_name(&dac->dev), dac->num_channels,
                    pbl_device_is_ready(&dac->dev) ? "" : " (not ready)");
  }

  return 0;
}

static int prv_cmd_write(const struct pbl_shell *sh, size_t argc, char **argv) {
  const struct pbl_device *dev = pbl_device_find(&pbl_dac_class, argv[1]);
  struct pbl_dac_channel channel;
  unsigned long id;
  unsigned long uv;
  int ret;

  if (dev == nullptr) {
    pbl_shell_error(sh, "unknown DAC '%s'", argv[1]);
    return -ENODEV;
  }

  if (pbl_shell_strtoul(argv[2], &id) != 0) {
    pbl_shell_error(sh, "invalid channel '%s'", argv[2]);
    return -EINVAL;
  }

  if (pbl_shell_strtoul(argv[3], &uv) != 0 || uv > INT32_MAX) {
    pbl_shell_error(sh, "invalid voltage '%s'", argv[3]);
    return -EINVAL;
  }

  channel = (struct pbl_dac_channel)PBL_DAC_CHANNEL(
      PBL_CONTAINER_OF(dev, const struct pbl_dac, dev), (uint32_t)id);
  ret = pbl_dac_write(&channel, (int32_t)uv);
  if (ret != 0) {
    pbl_shell_error(sh, "write failed (%d)", ret);
  }

  return ret;
}

static const struct pbl_shell_cmd sub_dac[] = {
  PBL_SHELL_CMD(list, nullptr, "List the DACs", prv_cmd_list),
  PBL_SHELL_CMD_ARG(write, nullptr, "Set the output of a channel <dac> <channel> <uV>",
                    prv_cmd_write, 4, 0),
  PBL_SHELL_SUBCMD_SET_END,
};

PBL_SHELL_CMD_REGISTER(dac, sub_dac, "Digital-to-analog converters", nullptr);
