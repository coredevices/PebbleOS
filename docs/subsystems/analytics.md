# Analytics

`subsys/analytics/` collects firmware metrics into hourly heartbeats. Its
public API is `include/pbl/analytics/analytics.h`. Without
`CONFIG_ANALYTICS`, the macros below compile to nothing beyond evaluating their
values.

## Metrics

Metrics are declared in `include/pbl/analytics/analytics.def` as unsigned,
signed, scaled, timer or string metrics, and updated by name from anywhere,
apps included, since the functions behind the macros are syscalls:

```c
PBL_ANALYTICS_ADD(button_pressed_count, 1);

PBL_ANALYTICS_TIMER_START(backlight_on_time_ms);
PBL_ANALYTICS_TIMER_STOP(backlight_on_time_ms);
```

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

Analytics keeps the current values. Each heartbeat it builds one packed record
from them, hands it to every storage, and resets them for the next period.
Running timers keep running across heartbeats.

The record's layout follows `analytics.def`, and it carries the firmware's build
ID. `tools/analytics_heartbeat_layout.py` extracts the layout from the
matching ELF file, for parsers.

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
