/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/drivers/sensor/driver.h>
#include <pbl/shell/shell.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

static const char *const s_types[PBL_SENSOR_TYPE_COUNT] = {
  [PBL_SENSOR_ACCEL] = "accelerometer", [PBL_SENSOR_ANGL_VEL] = "gyroscope",
  [PBL_SENSOR_MAGN] = "magnetometer",   [PBL_SENSOR_TEMP] = "thermometer",
  [PBL_SENSOR_PRESSURE] = "barometer",  [PBL_SENSOR_INTENSITY] = "intensity",
  [PBL_SENSOR_PROXIMITY] = "proximity", [PBL_SENSOR_ILLUMINANCE] = "illuminance",
};

/* Printed with 3 decimals: values read at 1000 times the unit printed. */
static const struct {
  const char *unit;
  uint32_t scale;
} s_units[PBL_SENSOR_TYPE_COUNT] = {
  [PBL_SENSOR_ACCEL] = {"m/s2", 1000U},         [PBL_SENSOR_ANGL_VEL] = {"rad/s", 1000U},
  [PBL_SENSOR_MAGN] = {"uT", 1000000000U},      [PBL_SENSOR_TEMP] = {"C", 1000U},
  [PBL_SENSOR_PRESSURE] = {"kPa", 1U},          [PBL_SENSOR_INTENSITY] = {"uA", 1000000000U},
  [PBL_SENSOR_PROXIMITY] = {"uA", 1000000000U}, [PBL_SENSOR_ILLUMINANCE] = {"lx", 1000U},
};

static const char *const s_events[PBL_SENSOR_EVENT_COUNT] = {
  [PBL_SENSOR_EVENT_SHAKE] = "shake",
  [PBL_SENSOR_EVENT_DOUBLE_TAP] = "double-tap",
};

static const char *const s_mods[] = {
  [PBL_SENSOR_MOD_NONE] = "-",
  [PBL_SENSOR_MOD_X] = "x",
  [PBL_SENSOR_MOD_Y] = "y",
  [PBL_SENSOR_MOD_Z] = "z",
  [PBL_SENSOR_MOD_TEMP_AMBIENT] = "ambient",
  [PBL_SENSOR_MOD_TEMP_OBJECT] = "object",
  [PBL_SENSOR_MOD_LIGHT_GREEN] = "green",
  [PBL_SENSOR_MOD_LIGHT_RED] = "red",
  [PBL_SENSOR_MOD_LIGHT_IR] = "ir",
};

static const char *const s_attrs[PBL_SENSOR_ATTR_COUNT] = {
  [PBL_SENSOR_ATTR_SAMPLING_FREQUENCY] = "sampling-frequency",
  [PBL_SENSOR_ATTR_REPORT_LATENCY] = "report-latency",
  [PBL_SENSOR_ATTR_BATCH_MAX] = "batch-max",
  [PBL_SENSOR_ATTR_RANGE] = "range",
  [PBL_SENSOR_ATTR_ENABLE] = "enable",
  [PBL_SENSOR_ATTR_LED_CURRENT] = "led-current",
  [PBL_SENSOR_ATTR_TIA_RESISTANCE] = "tia-resistance",
};

static int prv_lookup(const char *const *names, size_t num, const char *name) {
  for (size_t i = 0U; i < num; i++) {
    if (names[i] != nullptr && strcmp(names[i], name) == 0) {
      return (int)i;
    }
  }

  return -ENOENT;
}

static const char *prv_name(const char *const *names, size_t num, uint8_t i) {
  return (i < num && names[i] != nullptr) ? names[i] : "?";
}

static int prv_parse(const struct pbl_shell *sh, const char *arg, int32_t *val) {
  char *end;

  *val = (int32_t)strtol(arg, &end, 0);
  if (end == arg || *end != '\0') {
    pbl_shell_error(sh, "invalid value: %s", arg);
    return -EINVAL;
  }

  return 0;
}

/* A channel, as <type>[.<modifier>[.<index>]]. */
static int prv_spec(const struct pbl_shell *sh, const char *arg,
                    struct pbl_sensor_chan_spec *spec) {
  char buf[32];
  char *mod;
  char *idx;
  int type;
  int m = PBL_SENSOR_MOD_NONE;
  long i = 0;

  (void)snprintf(buf, sizeof(buf), "%s", arg);
  mod = strchr(buf, '.');
  if (mod != nullptr) {
    *mod++ = '\0';
    idx = strchr(mod, '.');
    if (idx != nullptr) {
      *idx++ = '\0';
      i = strtol(idx, nullptr, 10);
    }
    m = prv_lookup(s_mods, PBL_ARRAY_SIZE(s_mods), mod);
  }

  type = prv_lookup(s_types, PBL_ARRAY_SIZE(s_types), buf);
  if (type < 0 || m < 0 || i < 0 || i > UINT8_MAX) {
    pbl_shell_error(sh, "unknown channel %s", arg);
    return -EINVAL;
  }

  *spec = PBL_SENSOR_SPEC((uint8_t)type, (uint8_t)m, (uint8_t)i);

  return 0;
}

/* The name of a channel, its type alone for the plain channel of a type. */
static const char *prv_chan_name(char *buf, size_t size, struct pbl_sensor_chan_spec spec) {
  if (spec.mod == PBL_SENSOR_MOD_NONE && spec.idx == 0U) {
    return prv_name(s_types, PBL_ARRAY_SIZE(s_types), spec.type);
  }

  (void)snprintf(buf, size, "%s.%s.%u", prv_name(s_types, PBL_ARRAY_SIZE(s_types), spec.type),
                 prv_name(s_mods, PBL_ARRAY_SIZE(s_mods), spec.mod), spec.idx);

  return buf;
}

/* The channel to print for @p chan: a vector as a whole, any other channel on its own. */
static struct pbl_sensor_chan_spec prv_print_spec(const struct pbl_sensor_chan *chan) {
  bool vector = pbl_sensor_num_values(PBL_SENSOR_SPEC(chan->type)) == 3U;

  return PBL_SENSOR_SPEC(chan->type, vector ? PBL_SENSOR_MOD_NONE : chan->mod, chan->idx);
}

/* The next channel to print among @p chans, from @p pos, skipping those printed already. */
static bool prv_next_spec(const struct pbl_sensor_chan *chans, uint8_t num, uint8_t *pos,
                          struct pbl_sensor_chan_spec *spec) {
  while (*pos < num) {
    bool seen = false;

    *spec = prv_print_spec(&chans[*pos]);
    for (uint8_t i = 0U; i < *pos; i++) {
      struct pbl_sensor_chan_spec prev = prv_print_spec(&chans[i]);

      seen |= prev.type == spec->type && prev.mod == spec->mod && prev.idx == spec->idx;
    }

    (*pos)++;
    if (!seen) {
      return true;
    }
  }

  return false;
}

static const struct pbl_sensor *prv_find(const struct pbl_shell *sh, const char *name) {
  const struct pbl_device *dev;
  char *end;
  unsigned long idx = strtoul(name, &end, 10);
  bool by_idx = *name != '\0' && *end == '\0';
  unsigned long i = 0U;

  PBL_DEVICE_CLASS_FOREACH(&pbl_sensor_class, dev) {
    if (by_idx ? i == idx : strcmp(pbl_device_name(dev), name) == 0) {
      return PBL_CONTAINER_OF(dev, const struct pbl_sensor, dev);
    }
    i++;
  }

  pbl_shell_error(sh, "no sensor %s", name);
  return nullptr;
}

static int prv_cmd_list(const struct pbl_shell *sh, size_t argc, char **argv) {
  const struct pbl_device *dev;
  unsigned int i = 0U;

  PBL_DEVICE_CLASS_FOREACH(&pbl_sensor_class, dev) {
    const struct pbl_sensor *sensor = PBL_CONTAINER_OF(dev, const struct pbl_sensor, dev);
    const struct pbl_sensor_chan *chans;
    uint8_t num;

    pbl_shell_fprintf(sh, "%u: %s%s", i++, pbl_device_name(dev),
                      pbl_device_is_ready(dev) ? "" : " (not ready)");
    for (int e = 0; e < PBL_SENSOR_EVENT_COUNT; e++) {
      if (pbl_sensor_has_event(sensor, e)) {
        pbl_shell_fprintf(sh, " +%s", s_events[e]);
      }
    }
    pbl_shell_fprintf(sh, "\n");

    chans = pbl_sensor_get_chans(sensor, &num);
    for (uint8_t c = 0U; c < num; c++) {
      pbl_shell_print(sh, "  %s %s %u", prv_name(s_types, PBL_ARRAY_SIZE(s_types), chans[c].type),
                      prv_name(s_mods, PBL_ARRAY_SIZE(s_mods), chans[c].mod), chans[c].idx);
    }
  }

  return 0;
}

static const char *prv_milli(char *buf, size_t size, int32_t val) {
  (void)snprintf(buf, size, "%s%" PRIu32 ".%03" PRIu32, val < 0 ? "-" : "",
                 (uint32_t)llabs(val) / 1000U, (uint32_t)llabs(val) % 1000U);
  return buf;
}

static void prv_print_vals(const struct pbl_shell *sh, struct pbl_sensor_chan_spec spec,
                           const char *detail, const int32_t *val, const char *suffix) {
  char name[32], x[16], y[16], z[16];

  if (pbl_sensor_num_values(spec) == 3U) {
    pbl_shell_print(sh, "%s: %s%sx=%s y=%s z=%s %s%s", prv_chan_name(name, sizeof(name), spec),
                    detail, *detail ? ": " : "", prv_milli(x, sizeof(x), val[0]),
                    prv_milli(y, sizeof(y), val[1]), prv_milli(z, sizeof(z), val[2]),
                    s_units[spec.type].unit, suffix);
  } else {
    pbl_shell_print(sh, "%s: %s%s%s %s%s", prv_chan_name(name, sizeof(name), spec), detail,
                    *detail ? ": " : "", prv_milli(x, sizeof(x), val[0]), s_units[spec.type].unit,
                    suffix);
  }
}

static int prv_read_spec(const struct pbl_shell *sh, const struct pbl_sensor *sensor,
                         struct pbl_sensor_chan_spec spec) {
  char name[32];
  int32_t val[3];
  int ret;

  ret = pbl_sensor_read(sensor, spec, s_units[spec.type].scale, val, nullptr);
  if (ret != 0 && ret != -ERANGE) {
    pbl_shell_error(sh, "%s: read failed (%d)", prv_chan_name(name, sizeof(name), spec), ret);
    return ret;
  }

  prv_print_vals(sh, spec, "", val, (ret == -ERANGE) ? " (saturated)" : "");

  return 0;
}

static int prv_cmd_read(const struct pbl_shell *sh, size_t argc, char **argv) {
  const struct pbl_sensor *sensor = prv_find(sh, argv[1]);
  struct pbl_sensor_chan_spec spec;
  const struct pbl_sensor_chan *chans;
  uint8_t num;
  uint8_t pos = 0U;
  int ret;

  if (sensor == nullptr) {
    return -ENODEV;
  }

  if (argc > 2U) {
    ret = prv_spec(sh, argv[2], &spec);
    if (ret != 0) {
      return ret;
    }

    return prv_read_spec(sh, sensor, spec);
  }

  chans = pbl_sensor_get_chans(sensor, &num);
  while (prv_next_spec(chans, num, &pos, &spec)) {
    (void)prv_read_spec(sh, sensor, spec);
  }

  return 0;
}

static int prv_cmd_attr(const struct pbl_shell *sh, size_t argc, char **argv) {
  const struct pbl_sensor *sensor = prv_find(sh, argv[1]);
  int attr = prv_lookup(s_attrs, PBL_ARRAY_SIZE(s_attrs), argv[3]);
  struct pbl_sensor_chan_spec spec;
  int32_t val;
  int ret;

  if (sensor == nullptr) {
    return -ENODEV;
  }

  ret = prv_spec(sh, argv[2], &spec);
  if (ret != 0) {
    return ret;
  }

  if (attr < 0) {
    pbl_shell_error(sh, "unknown attribute");
    return -EINVAL;
  }

  if (argc > 4U) {
    ret = prv_parse(sh, argv[4], &val);
    if (ret != 0) {
      return ret;
    }
    ret = pbl_sensor_attr_set(sensor, spec, attr, &val);
  } else {
    ret = pbl_sensor_attr_get(sensor, spec, attr, &val);
  }

  if (ret != 0) {
    pbl_shell_error(sh, "failed (%d)", ret);
    return ret;
  }

  pbl_shell_print(sh, "%" PRId32, val);

  return 0;
}

static int prv_cmd_avail(const struct pbl_shell *sh, size_t argc, char **argv) {
  const struct pbl_sensor *sensor = prv_find(sh, argv[1]);
  int attr = prv_lookup(s_attrs, PBL_ARRAY_SIZE(s_attrs), argv[3]);
  struct pbl_sensor_attr_avail avail;
  struct pbl_sensor_chan_spec spec;
  int ret;

  if (sensor == nullptr) {
    return -ENODEV;
  }

  ret = prv_spec(sh, argv[2], &spec);
  if (ret != 0) {
    return ret;
  }

  if (attr < 0) {
    pbl_shell_error(sh, "unknown attribute");
    return -EINVAL;
  }

  ret = pbl_sensor_attr_get_avail(sensor, spec, attr, &avail);
  if (ret != 0) {
    pbl_shell_error(sh, "failed (%d)", ret);
    return ret;
  }

  if (avail.kind == PBL_SENSOR_AVAIL_RANGE && avail.num == 3U) {
    pbl_shell_print(sh, "%" PRId32 " to %" PRId32 ", step %" PRId32, avail.vals[0], avail.vals[2],
                    avail.vals[1]);
    return 0;
  }

  for (uint8_t i = 0U; i < avail.num; i++) {
    pbl_shell_fprintf(sh, "%s%" PRId32, i == 0U ? "" : " ", avail.vals[i]);
  }
  pbl_shell_fprintf(sh, "\n");

  return 0;
}

static int prv_cmd_flush(const struct pbl_shell *sh, size_t argc, char **argv) {
  const struct pbl_sensor *sensor = prv_find(sh, argv[1]);
  int ret;

  if (sensor == nullptr) {
    return -ENODEV;
  }

  ret = pbl_sensor_flush(sensor);
  if (ret != 0) {
    pbl_shell_error(sh, "failed (%d)", ret);
  }

  return ret;
}

static const char *const s_event_attrs[] = {
  [PBL_SENSOR_EVENT_ATTR_THRESHOLD] = "threshold",
};

/* The sensor streaming to the shell, one at a time. */
static const struct pbl_sensor *s_stream_sensor;
static const struct pbl_shell *s_stream_sh;

static void prv_stream_batch(const struct pbl_sensor *sensor, const struct pbl_sensor_batch *batch,
                             void *user_data) {
  const struct pbl_shell *sh = s_stream_sh;
  struct pbl_sensor_chan_spec spec;
  char detail[64];
  uint8_t pos = 0U;
  int32_t val[3];

  /* The latest frame of every channel the batch has. */
  while (prv_next_spec(batch->chans, batch->num_chans, &pos, &spec)) {
    uint16_t frames = pbl_sensor_num_frames(batch, spec.type);
    int ret;

    if (frames == 0U) {
      continue;
    }

    ret = pbl_sensor_decode(sensor, batch, spec, s_units[spec.type].scale, frames - 1U, 1U, val);
    if (ret <= 0 && ret != -ERANGE) {
      continue;
    }

    (void)snprintf(detail, sizeof(detail), "%u frames %" PRIu32 " us apart, at %" PRIu64 " us",
                   frames, batch->interval_us,
                   pbl_sensor_frame_time(batch, spec.type, frames - 1U));
    prv_print_vals(sh, spec, detail, val, "");
  }
}

static void prv_stream_event(const struct pbl_sensor *sensor, const struct pbl_sensor_event *event,
                             void *user_data) {
  pbl_shell_print(s_stream_sh, "%s: %s%s at %" PRIu64 " us", s_events[event->type],
                  event->direction < 0 ? "-" : "+", s_mods[event->mod], event->timestamp_us);
}

static const struct pbl_sensor_listener s_stream_listener = {
  .batch = prv_stream_batch,
  .event = prv_stream_event,
};

static int prv_cmd_stream(const struct pbl_shell *sh, size_t argc, char **argv) {
  const struct pbl_sensor *sensor = prv_find(sh, argv[1]);
  int ret;

  if (sensor == nullptr) {
    return -ENODEV;
  }

  if (strcmp(argv[2], "off") == 0) {
    if (sensor != s_stream_sensor) {
      pbl_shell_error(sh, "not streaming");
      return -EINVAL;
    }

    s_stream_sensor = nullptr;
    return pbl_sensor_set_listener(sensor, nullptr);
  }

  if (strcmp(argv[2], "on") != 0) {
    pbl_shell_error(sh, "on or off");
    return -EINVAL;
  }

  if (s_stream_sensor != nullptr) {
    pbl_shell_error(sh, "already streaming a sensor");
    return -EBUSY;
  }

  s_stream_sh = sh;
  ret = pbl_sensor_set_listener(sensor, &s_stream_listener);
  if (ret != 0) {
    pbl_shell_error(sh, "the sensor has a listener (%d)", ret);
    return ret;
  }

  s_stream_sensor = sensor;

  return 0;
}

static int prv_cmd_event(const struct pbl_shell *sh, size_t argc, char **argv) {
  const struct pbl_sensor *sensor = prv_find(sh, argv[1]);
  int event = prv_lookup(s_events, PBL_ARRAY_SIZE(s_events), argv[2]);
  int attr = prv_lookup(s_event_attrs, PBL_ARRAY_SIZE(s_event_attrs), argv[3]);
  int32_t val;
  int ret;

  if (sensor == nullptr) {
    return -ENODEV;
  }

  if (event >= 0 && argc == 4U && (strcmp(argv[3], "on") == 0 || strcmp(argv[3], "off") == 0)) {
    ret = pbl_sensor_set_event(sensor, event, strcmp(argv[3], "on") == 0);
    if (ret != 0) {
      pbl_shell_error(sh, "failed (%d)", ret);
    }
    return ret;
  }

  if (event < 0 || attr < 0) {
    pbl_shell_error(sh, "unknown event or attribute");
    return -EINVAL;
  }

  if (argc > 4U) {
    ret = prv_parse(sh, argv[4], &val);
    if (ret != 0) {
      return ret;
    }
    ret = pbl_sensor_event_attr_set(sensor, event, attr, &val);
  } else {
    ret = pbl_sensor_event_attr_get(sensor, event, attr, &val);
  }

  if (ret != 0) {
    pbl_shell_error(sh, "failed (%d)", ret);
    return ret;
  }

  pbl_shell_print(sh, "%" PRId32, val);

  return 0;
}

static const struct pbl_shell_cmd sub_sensor[] = {
  PBL_SHELL_CMD(list, nullptr, "List the sensors", prv_cmd_list),
  PBL_SHELL_CMD_ARG(read, nullptr, "Read a sensor: read <sensor> [channel]", prv_cmd_read, 2, 1),
  PBL_SHELL_CMD_ARG(attr, nullptr,
                    "Get or set an attribute: attr <sensor> <channel> <attr> [value]", prv_cmd_attr,
                    4, 1),
  PBL_SHELL_CMD_ARG(avail, nullptr,
                    "Get the values an attribute takes: avail <sensor> <channel> <attr>",
                    prv_cmd_avail, 4, 0),
  PBL_SHELL_CMD_ARG(flush, nullptr, "Report the frames a sensor has queued: flush <sensor>",
                    prv_cmd_flush, 2, 0),
  PBL_SHELL_CMD_ARG(event, nullptr,
                    "Detect an event, get or set an attribute of it: event <sensor> <event> "
                    "on|off|<attr> [value]",
                    prv_cmd_event, 4, 1),
  PBL_SHELL_CMD_ARG(stream, nullptr,
                    "Print the batches and events of a sensor: stream <sensor> on|off",
                    prv_cmd_stream, 3, 0),
  PBL_SHELL_SUBCMD_SET_END,
};

PBL_SHELL_CMD_REGISTER(sensor, sub_sensor, "Sensors", nullptr);
