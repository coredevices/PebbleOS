/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/device.h>
#include <pbl/pm_runtime.h>
#include <pbl/shell/shell.h>

static const char *prv_status(const struct pbl_device *dev) {
  switch (dev->state->status) {
    case PBL_DEVICE_UNINIT:
      return "uninitialized";
    case PBL_DEVICE_INITIALIZING:
      return "initializing";
    case PBL_DEVICE_READY:
      return "ready";
    case PBL_DEVICE_FAILED:
      return (dev->state->res == -ENODEV) ? "absent" : "failed";
    default:
      return "?";
  }
}

static int prv_cmd_list(const struct pbl_shell *sh, size_t argc, char **argv) {
  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_device *const, devices, it) {
    const struct pbl_device *dev = *it;
    const char *parent = (dev->parent != nullptr) ? pbl_device_name(dev->parent) : "-";
    const char *cls = (dev->cls != nullptr) ? dev->cls->name : "-";

    if (dev->state->status == PBL_DEVICE_FAILED && dev->state->res != -ENODEV) {
      pbl_shell_print(sh, "%-24s %-16s %-24s %s (%d)", pbl_device_name(dev), cls, parent,
                      prv_status(dev), dev->state->res);
    } else {
      pbl_shell_print(sh, "%-24s %-16s %-24s %s", pbl_device_name(dev), cls, parent,
                      prv_status(dev));
    }
  }

  return 0;
}

#ifdef CONFIG_PM
static const char *const s_rpm_status[] = {
  [PBL_RPM_SUSPENDED] = "suspended",
  [PBL_RPM_ACTIVE] = "active",
  [PBL_RPM_RESUMING] = "resuming",
  [PBL_RPM_SUSPENDING] = "suspending",
};

static int prv_cmd_pm(const struct pbl_shell *sh, size_t argc, char **argv) {
  PBL_ITERABLE_SECTION_FOREACH(const struct pbl_device *const, devices, it) {
    const struct pbl_dev_pm_info *pm = &(*it)->state->power;

    if (!pm->enabled) {
      continue;
    }

    pbl_shell_print(sh, "%-24s %-10s usage %u children %u%s%s", pbl_device_name(*it),
                    s_rpm_status[pm->runtime_status], pm->usage_count, pm->child_count,
                    pm->irq_safe ? " irq-safe" : "", pm->forbidden ? " forbidden" : "");
  }

  return 0;
}
#endif

static const struct pbl_shell_cmd sub_device[] = {
  PBL_SHELL_CMD(list, nullptr, "List every device: class, parent and state", prv_cmd_list),
#ifdef CONFIG_PM
  PBL_SHELL_CMD(pm, nullptr, "List the runtime power state of managed devices", prv_cmd_pm),
#endif
  PBL_SHELL_SUBCMD_SET_END,
};

PBL_SHELL_CMD_REGISTER(device, sub_device, "Devices", nullptr);
