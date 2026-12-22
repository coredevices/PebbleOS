# BlobDB endpoint

BlobDB is the key-value store the phone uses to push data to the watch
(notifications, timeline pins, app metadata, weather, settings, …). Two
Pebble Protocol endpoints speak it: `0xb1db` for phone-initiated writes
(`pebble/apps/common/services/blob_db/endpoint.c`) and `0xb2db` for watch-initiated
sync (`pebble/apps/common/services/blob_db/endpoint2.c`). Command opcodes and
response codes are in `pebble/include/pebble/services/blob_db/endpoint_private.h`,
database ids in `pebble/include/pebble/services/blob_db/api.h`. All multi-byte
fields are little-endian.

## Commands (endpoint `0xb1db`)

Every message starts with a `uint8_t` command and a `uint16_t` token the
watch echoes in its response. Keys and values are length-prefixed:
`uint8_t key_size` + key bytes, `uint16_t value_size` + value bytes.

| Command                  | Opcode | Body after token                              |
| ------------------------ | ------ | --------------------------------------------- |
| INSERT                   | `0x01` | database id (`uint8_t`), key, value           |
| DELETE                   | `0x04` | database id, key                              |
| CLEAR                    | `0x05` | database id — drops all entries               |
| INSERT_WITH_TIMESTAMP    | `0x0D` | database id, `uint32_t` timestamp, key, value |
| INSERT_WITH_TIMESTAMP_64 | `0x0E` | database id, `int64_t` timestamp, key, value  |
| INSERT_64                | `0x11` | database id, key, value                       |

`0x02` (READ) and `0x03` (UPDATE) are defined but not implemented.
INSERT_WITH_TIMESTAMP is for conflict resolution: if the watch's copy is
newer, it answers DATA_STALE and the phone should re-sync. The timestamp
is currently only honored for the Settings database, which stores it as the
record's last modified time; other databases treat it as a plain INSERT.
From protocol version 2, a Settings key the firmware doesn't know is
answered DB_NOT_SUPPORTED instead of DATA_STALE. INSERT_WITH_TIMESTAMP_64
is the same with a 64-bit time and treated as INSERT_64. INSERT_64 is
INSERT with 64-bit timeline items, see below.

The watch responds to every command with `uint16_t token` +
`uint8_t response code`:

| Code   | Meaning                                       |
| ------ | --------------------------------------------- |
| `0x01` | SUCCESS                                       |
| `0x02` | GENERAL_FAILURE                               |
| `0x03` | INVALID_OPERATION                             |
| `0x04` | INVALID_DATABASE_ID                           |
| `0x05` | INVALID_DATA                                  |
| `0x06` | KEY_DOES_NOT_EXIST                            |
| `0x07` | DATABASE_FULL                                 |
| `0x08` | DATA_STALE                                    |
| `0x09` | DB_NOT_SUPPORTED                              |
| `0x0A` | DB_LOCKED                                     |
| `0x0B` | TRY_LATER (endpoint not accepting writes yet) |

## Sync commands (endpoint `0xb2db`)

Opcodes `0x06`–`0x0C` (DIRTY_DBS, START_SYNC, WRITE, WRITEBACK,
SYNC_DONE, VERSION, DIRTY_ALL) implement watch→phone writeback of dirty
records; responses to these set bit 7 of the opcode. VERSION reports the
protocol version (currently 2). Message layouts are the packed structs
in `endpoint2.c`. WRITE_64 (`0x0F`) and WRITEBACK_64 (`0x10`) replace
WRITE and WRITEBACK, with an `int64_t` instead of a `uint32_t` last
updated time, for phones with the time64 capability. The phone answers
them with `0x8F` and `0x90`, laid out as the responses to WRITE and
WRITEBACK (`0x88` and `0x89`).

## 64-bit times

The timeline item header of Pins, Reminders and Notifs values has a
`uint32_t` timestamp in INSERT and INSERT_WITH_TIMESTAMP, and an
`int64_t` one in INSERT_64 and INSERT_WITH_TIMESTAMP_64. The opcode
alone gives the layout, whatever the capabilities of the sender. A
64-bit timestamp must be between 0 and 253402300799
(9999-12-31 23:59:59 UTC), or the insert fails with INVALID_DATA.

Phones advertise 64-bit time support with capability bit 31
(`PBL_PP_CAP_TIME64`). To those phones the watch sends WRITE_64 and
WRITEBACK_64, with values as it stores them. Other phones get WRITE and
WRITEBACK, with timeline items in the 32-bit layout and time attributes
(LastUpdated, Timestamp, MuteExpiration) 4 bytes long, clamped to
32 unsigned bits; that also applies to iOSNotifPref values.

Time attributes are not tied to the command: in either direction, and
with any of these commands, one is 4 bytes long, unsigned, or 8 bytes
long, signed, as its attribute length says. The watch writes 4 bytes
while the time fits in 32 unsigned bits, so a phone with the time64
capability gets both lengths and has to accept both.

## Database ids

| Id     | Database     | Id     | Database      |
| ------ | ------------ | ------ | ------------- |
| `0x00` | Test         | `0x07` | Prefs         |
| `0x01` | Pins         | `0x08` | Contacts      |
| `0x02` | Apps         | `0x09` | WatchAppPrefs |
| `0x03` | Reminders    | `0x0A` | Health        |
| `0x04` | Notifs       | `0x0B` | AppGlance     |
| `0x05` | Weather      | `0x0C` | Settings      |
| `0x06` | iOSNotifPref | `0x0D` | Chats         |
|        |              | `0x0E` | ChatMessages  |
|        |              | `0x0F` | Networks      |

See {ref}`pp-chat-history` for the three Chat record formats.

New databases register a `BlobDBId` and an entry in `s_blob_dbs` in
`pebble/apps/common/services/blob_db/api.c`.

## App permissions

Firmware with capability bit 27 (`app_permissions_support`) accepts an optional
little-endian `uint32_t` permissions field appended to existing AppDB metadata.
The watch keeps it in a separate record keyed by the app UUID. Only the
extended form sets or clears it; legacy-size metadata leaves it unchanged. The
watch trusts the companion to set it only from its own consent UI, see the
Trust section of [Local microphone capture](local-microphone.md).

| Bit | Permission |
|---|---|
| 0 | Microphone, see [Local microphone capture](local-microphone.md) |
