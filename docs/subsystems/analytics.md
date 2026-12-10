# Analytics

`subsys/analytics/` collects firmware metrics into hourly heartbeats. Its
public API is `include/pbl/analytics/analytics.h`. Without
`CONFIG_ANALYTICS`, the macros below compile to nothing beyond evaluating their
values.

## Metrics

A metric is defined in the file that updates it, as an unsigned, signed,
scaled, timer or string metric. Metrics are gathered at link time, so
analytics does not list them, and code that is not built adds none:

```c
PBL_ANALYTICS_METRIC_DEFINE_UNSIGNED(button_pressed_count);
PBL_ANALYTICS_METRIC_DEFINE_SCALED_UNSIGNED(battery_voltage, 1000);
PBL_ANALYTICS_METRIC_DEFINE_TIMER(backlight_on_time_ms);
PBL_ANALYTICS_METRIC_DEFINE_STRING(watchface_name, 32);
```

Names are unique among metrics; a second definition fails to link. Metrics are
then updated by name from anywhere, apps included, since the functions behind
the macros are syscalls. Other files use a metric without declaring it, and a
metric nobody defines fails to link:

```c
PBL_ANALYTICS_ADD(button_pressed_count, 1);

PBL_ANALYTICS_TIMER_START(backlight_on_time_ms);
PBL_ANALYTICS_TIMER_STOP(backlight_on_time_ms);
```

`PBL_ANALYTICS_KEY()` gives the metric itself, e.g. for tables of metrics;
there, a metric from another file is declared with
`PBL_ANALYTICS_METRIC_DECLARE()`.

## Collectors

A metric that is only worth computing once per period comes from a collector:
a function next to the state it reads, called on the system task right before
each heartbeat. Collectors are gathered at link time, so analytics does not
know about them and a firmware without the code has no collector to stub:

```c
static void prv_collect_pfs_stats(void) {
  PBL_ANALYTICS_SET_UNSIGNED(pfs_space_free_kb, get_available_pfs_space() / 1024);
}
PBL_ANALYTICS_COLLECTOR_DEFINE(prv_collect_pfs_stats);
```

They run in no particular order, so a collector must not depend on another.

## Heartbeats

Analytics keeps the current values. Each heartbeat it builds one record from
them, hands it to every storage, and resets them for the next period. Running
timers keep running across heartbeats.

The record holds a version byte, the realtime timestamp (64 bits) and the
build ID (20 bytes), then each metric in name order: integers and timers take
32 bits, scaled metrics 32 bits and their 16-bit scale, and strings their length
plus a NUL. All values are little endian.

Each metric also reserves its bytes of the record, which the linker gathers
into a buffer of the record's length, so building a record never allocates.

The build writes the layout to `analytics.layout.json`, next to the ELF
file: the record version, the build ID, and the offset, size and type of each
field, with the scale of scaled metrics. It is read from the
`.analytics_schema` section of the ELF file, which is never loaded. Parsers look
the layout up by the build ID the record carries.

## Storage

A storage takes the heartbeat records, e.g. to keep them or send them
elsewhere. Storages are defined with `PBL_ANALYTICS_STORAGE_DEFINE()` from
`include/pbl/analytics/storage.h` and gathered at link time like collectors:

```c
static int prv_init(size_t len) {
  return my_log_open(len);
}

static int prv_store(const void *record, size_t len) {
  return my_log_write(record, len);
}
PBL_ANALYTICS_STORAGE_DEFINE(my_log, prv_init, prv_store);
```

The optional `init` gets the record length and is queued by
`pbl_analytics_init()`, so the application calls it once everything its storages
use is ready. `init` and `store` both run on the system work queue. Metrics
can be updated before. A storage that fails returns a negative errno; the record
is then lost for that storage. Without any storage, records are dropped.

## Shell

| Command | Description |
| --- | --- |
| `analytics heartbeat` | Collect and log a heartbeat now |
| `analytics metrics` | Dump the current metrics |
