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
  [PBL_SENSOR_ACCEL] = "accelerometer",
  [PBL_SENSOR_ANGL_VEL] = "gyroscope",
  [PBL_SENSOR_MAGN] = "magnetometer",
  [PBL_SENSOR_TEMP] = "thermometer",
  [PBL_SENSOR_PRESSURE] = "barometer"
};

/* Printed with 3 decimals: values read at 1000 times the unit printed. */
static const struct {
  const char *unit;
  uint32_t scale;
} s_units[PBL_SENSOR_TYPE_COUNT] = {
  [PBL_SENSOR_ACCEL] = {"m/s2", 1000U},
  [PBL_SENSOR_ANGL_VEL] = {"rad/s", 1000U},
  [PBL_SENSOR_MAGN] = {"uT", 1000000000U},
  [PBL_SENSOR_TEMP] = {"C", 1000U},
  [PBL_SENSOR_PRESSURE] = {"kPa", 1U}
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
};

static const char *const s_attrs[PBL_SENSOR_ATTR_COUNT] = {
  [PBL_SENSOR_ATTR_SAMPLING_FREQUENCY] = "sampling-frequency",
  [PBL_SENSOR_ATTR_REPORT_LATENCY] = "report-latency",
  [PBL_SENSOR_ATTR_BATCH_MAX] = "batch-max",
  [PBL_SENSOR_ATTR_RANGE] = "range",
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

static int prv_cmd_read(const struct pbl_shell *sh, size_t argc, char **argv) {
  const struct pbl_sensor *sensor = prv_find(sh, argv[1]);
  char x[16], y[16], z[16];
  const char *saturated;
  int32_t val[3];
  int ret;

  if (sensor == nullptr) {
    return -ENODEV;
  }

  if (argc > 2U && prv_lookup(s_types, PBL_ARRAY_SIZE(s_types), argv[2]) < 0) {
    pbl_shell_error(sh, "unknown type");
    return -EINVAL;
  }

  for (int t = 0; t < PBL_SENSOR_TYPE_COUNT; t++) {
    if (!pbl_sensor_has_type(sensor, t) || (argc > 2U && strcmp(argv[2], s_types[t]) != 0)) {
      continue;
    }

    ret = pbl_sensor_read(sensor, PBL_SENSOR_SPEC(t), s_units[t].scale, val, nullptr);
    saturated = (ret == -ERANGE) ? " (saturated)" : "";
    if (ret != 0 && ret != -ERANGE) {
      pbl_shell_error(sh, "%s: read failed (%d)", s_types[t], ret);
    } else if (pbl_sensor_num_values(PBL_SENSOR_SPEC(t)) == 3U) {
      pbl_shell_print(sh, "%s: x=%s y=%s z=%s %s%s", s_types[t], prv_milli(x, sizeof(x), val[0]),
                      prv_milli(y, sizeof(y), val[1]), prv_milli(z, sizeof(z), val[2]),
                      s_units[t].unit, saturated);
    } else {
      pbl_shell_print(sh, "%s: %s %s%s", s_types[t], prv_milli(x, sizeof(x), val[0]),
                      s_units[t].unit, saturated);
    }
  }

  return 0;
}

static int prv_cmd_attr(const struct pbl_shell *sh, size_t argc, char **argv) {
  const struct pbl_sensor *sensor = prv_find(sh, argv[1]);
  int type = prv_lookup(s_types, PBL_ARRAY_SIZE(s_types), argv[2]);
  int attr = prv_lookup(s_attrs, PBL_ARRAY_SIZE(s_attrs), argv[3]);
  int32_t val;
  int ret;

  if (sensor == nullptr) {
    return -ENODEV;
  }

  if (type < 0 || attr < 0) {
    pbl_shell_error(sh, "unknown type or attribute");
    return -EINVAL;
  }

  if (argc > 4U) {
    ret = prv_parse(sh, argv[4], &val);
    if (ret != 0) {
      return ret;
    }
    ret = pbl_sensor_attr_set(sensor, PBL_SENSOR_SPEC(type), attr, &val);
  } else {
    ret = pbl_sensor_attr_get(sensor, PBL_SENSOR_SPEC(type), attr, &val);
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
  int type = prv_lookup(s_types, PBL_ARRAY_SIZE(s_types), argv[2]);
  int attr = prv_lookup(s_attrs, PBL_ARRAY_SIZE(s_attrs), argv[3]);
  struct pbl_sensor_attr_avail avail;
  int ret;

  if (sensor == nullptr) {
    return -ENODEV;
  }

  if (type < 0 || attr < 0) {
    pbl_shell_error(sh, "unknown type or attribute");
    return -EINVAL;
  }

  ret = pbl_sensor_attr_get_avail(sensor, PBL_SENSOR_SPEC(type), attr, &avail);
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
  char x[16], y[16], z[16];
  int32_t val[3];

  /* The latest frame of every type the batch has. */
  for (int t = 0; t < PBL_SENSOR_TYPE_COUNT; t++) {
    uint16_t frames = pbl_sensor_num_frames(batch, t);
    int ret;

    if (frames == 0U) {
      continue;
    }

    ret = pbl_sensor_decode(sensor, batch, PBL_SENSOR_SPEC(t), s_units[t].scale, frames - 1U, 1U,
                            val);
    if (ret <= 0 && ret != -ERANGE) {
      continue;
    }

    if (pbl_sensor_num_values(PBL_SENSOR_SPEC(t)) == 3U) {
      pbl_shell_print(
          sh, "%s: %u frames %" PRIu32 " us apart, at %" PRIu64 " us: x=%s y=%s z=%s %s",
          s_types[t], frames, batch->interval_us, pbl_sensor_frame_time(batch, t, frames - 1U),
          prv_milli(x, sizeof(x), val[0]), prv_milli(y, sizeof(y), val[1]),
          prv_milli(z, sizeof(z), val[2]), s_units[t].unit);
    } else {
      pbl_shell_print(sh, "%s: %u frames %" PRIu32 " us apart, at %" PRIu64 " us: %s %s",
                      s_types[t], frames, batch->interval_us,
                      pbl_sensor_frame_time(batch, t, frames - 1U), prv_milli(x, sizeof(x), val[0]),
                      s_units[t].unit);
    }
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
  PBL_SHELL_CMD_ARG(read, nullptr, "Read a sensor: read <sensor> [type]", prv_cmd_read, 2, 1),
  PBL_SHELL_CMD_ARG(attr, nullptr, "Get or set an attribute: attr <sensor> <type> <attr> [value]",
                    prv_cmd_attr, 4, 1),
  PBL_SHELL_CMD_ARG(avail, nullptr,
                    "Get the values an attribute takes: avail <sensor> <type> <attr>",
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
