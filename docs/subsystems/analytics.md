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

### Bluetooth Classic

Use `pebble bt calls` for the live hands-free setting, connection policy and
service status. Startup, setting changes and hourly collection log
`Classic calls enabled=… on_demand=…`. The heartbeat samples `bt_hfp_mode`
at collection. Values are 0 for unavailable, 1 for disabled, 2 for always
connected and 3 for on demand. Like other integer metrics, the shell's
`analytics metrics` snapshot can read zero after a heartbeat resets it.

For power analysis, use elapsed milliseconds in each heartbeat.

- `bt_classic_scan_time_ms` measures time with page scanning enabled.
  `bt_classic_page_time_ms` measures outstanding local pages, including
  retries and a page that completes after cancellation. These can overlap.
- `bt_classic_connected_time_ms` counts time with any Classic link up.
  `bt_classic_sniff_time_ms` counts the subset when all connected links
  are in sniff mode. Subtract it to get time with any active link.
- `bt_hfp_connected_time_ms` measures hands-free service availability.
  `bt_hfp_audio_time_ms` measures the audio link, including audio the watch
  immediately returns to the phone. These timers overlap Classic link time.

`bt_classic_page_count` counts local pages accepted by the host.
`bt_classic_connect_count` includes incoming connections.
`bt_classic_connect_failure_count` counts page submission errors and failed
link completions. `bt_hfp_failure_count` counts hands-free setup, command
and audio errors. These are event counts, so one call can have several
failures. `bt_hfp_ring_timeout_count` counts unanswered deadlines separately.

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
