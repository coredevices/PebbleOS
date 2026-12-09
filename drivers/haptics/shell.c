/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdint.h>
#include <string.h>

#include <pbl/drivers/haptics.h>
#include <pbl/shell/shell.h>
#include <pbl/util/bits.h>
#include <pbl/util/size.h>

static const char *const s_primitives[PBL_HAPTICS_PRIMITIVE_COUNT] = {
  [PBL_HAPTICS_PRIMITIVE_TICK] = "tick",
  [PBL_HAPTICS_PRIMITIVE_CLICK] = "click",
  [PBL_HAPTICS_PRIMITIVE_THUD] = "thud",
};

static int prv_parse_amplitude(const struct pbl_shell *sh, const char *arg, uint8_t *amplitude) {
  unsigned long val;

  if (pbl_shell_strtoul(arg, &val) != 0 || val > PBL_HAPTICS_AMPLITUDE_MAX) {
    pbl_shell_error(sh, "invalid amplitude '%s'", arg);
    return -EINVAL;
  }

  *amplitude = (uint8_t)val;

  return 0;
}

static int prv_parse_primitive(const struct pbl_shell *sh, const char *arg, size_t *primitive) {
  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_primitives); i++) {
    if (strcmp(arg, s_primitives[i]) == 0) {
      *primitive = i;
      return 0;
    }
  }

  pbl_shell_error(sh, "unknown primitive '%s'", arg);

  return -EINVAL;
}

static int prv_cmd_props(const struct pbl_shell *sh, size_t argc, char **argv) {
  const struct pbl_haptics_props *props = pbl_haptics_get_props(HAPTICS);

  pbl_shell_print(sh, "actuator: %s", props->actuator == PBL_HAPTICS_ACTUATOR_LRA ? "LRA" : "ERM");
  if (props->f0_hz != 0U) {
    pbl_shell_print(sh, "f0: %u Hz", props->f0_hz);
  }
  pbl_shell_print(sh, "amplitude control: %s",
                  (props->caps & PBL_HAPTICS_CAP_AMPLITUDE) != 0U ? "yes" : "no");
  pbl_shell_print(sh, "brake: %s", (props->caps & PBL_HAPTICS_CAP_BRAKE) != 0U ? "yes" : "no");
  if (props->primitives != 0U) {
    pbl_shell_print(sh, "primitive amplitude: up to %u", props->amplitude_max);
  }
  pbl_shell_print(sh, "calibration: %s",
                  (props->caps & PBL_HAPTICS_CAP_CALIBRATE) != 0U ? "yes" : "no");
  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_primitives); i++) {
    if ((props->primitives & PBL_BIT(i)) != 0U) {
      pbl_shell_print(sh, "primitive: %s", s_primitives[i]);
    }
  }

  return 0;
}

static int prv_cmd_on(const struct pbl_shell *sh, size_t argc, char **argv) {
  uint8_t amplitude = PBL_HAPTICS_AMPLITUDE_MAX;
  int ret;

  if (argc > 1 && prv_parse_amplitude(sh, argv[1], &amplitude) != 0) {
    return -EINVAL;
  }

  ret = pbl_haptics_on(HAPTICS, amplitude);
  if (ret != 0) {
    pbl_shell_error(sh, "on failed (%d)", ret);
  }

  return ret;
}

static int prv_cmd_off(const struct pbl_shell *sh, size_t argc, char **argv) {
  int ret;

  ret = pbl_haptics_off(HAPTICS);
  if (ret != 0) {
    pbl_shell_error(sh, "off failed (%d)", ret);
  }

  return ret;
}

static int prv_cmd_play(const struct pbl_shell *sh, size_t argc, char **argv) {
  uint8_t scale = PBL_HAPTICS_AMPLITUDE_MAX;
  uint32_t duration_ms;
  size_t primitive;
  int ret;

  if (prv_parse_primitive(sh, argv[1], &primitive) != 0) {
    return -EINVAL;
  }

  if (argc > 2 && prv_parse_amplitude(sh, argv[2], &scale) != 0) {
    return -EINVAL;
  }

  ret = pbl_haptics_play(HAPTICS, (enum pbl_haptics_primitive)primitive, scale, &duration_ms);
  if (ret != 0) {
    pbl_shell_error(sh, "play failed (%d)", ret);
    return ret;
  }

  pbl_shell_print(sh, "playing for %u ms", (unsigned int)duration_ms);

  return 0;
}

static int prv_cmd_set(const struct pbl_shell *sh, size_t argc, char **argv) {
  struct pbl_haptics_primitive_cfg cfg;
  unsigned long duration_us;
  unsigned long amplitude;
  size_t primitive;
  int ret;

  if (prv_parse_primitive(sh, argv[1], &primitive) != 0) {
    return -EINVAL;
  }

  if (pbl_shell_strtoul(argv[2], &duration_us) != 0 || duration_us > UINT32_MAX ||
      pbl_shell_strtoul(argv[3], &amplitude) != 0 || amplitude > UINT16_MAX) {
    pbl_shell_error(sh, "invalid duration or amplitude");
    return -EINVAL;
  }

  cfg.duration_us = (uint32_t)duration_us;
  cfg.amplitude = (uint16_t)amplitude;

  ret = pbl_haptics_set_primitive(HAPTICS, (enum pbl_haptics_primitive)primitive, &cfg);
  if (ret != 0) {
    pbl_shell_error(sh, "set failed (%d)", ret);
  }

  return ret;
}

static int prv_cmd_cal(const struct pbl_shell *sh, size_t argc, char **argv) {
  uint8_t data[PBL_HAPTICS_CALIBRATION_SIZE_MAX];
  size_t len;
  int ret;

  ret = pbl_haptics_calibrate(HAPTICS, data, &len);
  if (ret != 0) {
    pbl_shell_error(sh, "calibration failed (%d)", ret);
    return ret;
  }

  pbl_shell_hexdump(sh, data, len);

  return 0;
}

static const struct pbl_shell_cmd sub_haptics[] = {
  PBL_SHELL_CMD(props, nullptr, "Show the actuator properties", prv_cmd_props),
  PBL_SHELL_CMD_ARG(on, nullptr, "Vibrate at [amplitude 0-100]", prv_cmd_on, 1, 1),
  PBL_SHELL_CMD(off, nullptr, "Stop vibrating", prv_cmd_off),
  PBL_SHELL_CMD_ARG(play, nullptr, "Play <tick|click|thud> at [scale 1-100]", prv_cmd_play, 2, 1),
  PBL_SHELL_CMD_ARG(set, nullptr, "Drive <tick|click|thud> for <us> at <amplitude 1-max>",
                    prv_cmd_set, 4, 0),
  PBL_SHELL_CMD(cal, nullptr, "Calibrate the driver to its actuator", prv_cmd_cal),
  PBL_SHELL_SUBCMD_SET_END,
};

PBL_SHELL_CMD_REGISTER(haptics, sub_haptics, "Haptic actuator", nullptr);
