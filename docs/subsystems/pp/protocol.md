# Wire protocol

This page describes the Pebble protocol messages, independently of the link
that carries them. The definitions are in `include/pbl/pp/protocol.h`.

## Messages

A message is a 4-byte header followed by its payload. Header fields are big
endian:

| Offset | Size | Field |
|---|---|---|
| 0 | 2 | Payload length |
| 2 | 2 | Endpoint ID |
| 4 | length | Payload |

| Limit | Value | |
|---|---|---|
| `PBL_PP_MAX_INBOUND_PAYLOAD_PRIVATE` | 2044 bytes | From the Pebble mobile app |
| `PBL_PP_MAX_INBOUND_PAYLOAD_PUBLIC` | 144 bytes | What apps without PebbleKit JS are told to expect |
| `PBL_PP_MAX_OUTBOUND_PAYLOAD` | 656 bytes | To the phone |

Messages follow each other with nothing in between: the stream carries no
other framing, and a link may split it anywhere. Payloads are in each
endpoint's own format, most of them little endian.

## Endpoints

| ID | Name | In PRF | Defined in |
|---|---|---|---|
| `0x0000` | Meta | yes | `subsys/pp/meta.c` |
| `0x000b` | Clock (time) | | `pebble/apps/common/services/clock/service.c` |
| `0x0010` | System version | yes | `pebble/apps/common/services/system_versions/service.c` |
| `0x0011` | Remote version | yes | `subsys/pp/version.c` |
| `0x0012` | System message | yes | `pebble/apps/common/services/system_message/service.c` |
| `0x0020` | Music | | `pebble/apps/common/services/music/endpoint.c` |
| `0x0021` | Phone | | `pebble/apps/common/services/phone_pp/service.c` |
| `0x0030` | AppMessage | | `pebble/apps/common/services/app_message/app_message_receiver.c` |
| `0x0031` | Launcher AppMessage | | `pebble/apps/common/process_management/launcher_app_message.c` |
| `0x0033` | BLE control | yes | `pebble/apps/common/services/bluetooth/pp_ble_control.c` |
| `0x0034` | App run state | | `pebble/apps/common/process_management/app_run_state.c` |
| `0x0035` | Imaging | | `pebble/apps/common/services/imaging/imaging.c` |
| `0x0037` | Chat history | | `pebble/apps/common/services/send_text_service/chat.c` |
| `0x038f` | Health sync | | `pebble/apps/common/services/health_sync_endpoint/service.c` |
| `0x07d1` | Ping | | `pebble/apps/common/services/ping/service.c` |
| `0x07d2` | Log dump | yes | `pebble/apps/common/services/log_dump_endpoint/service.c` |
| `0x07d3` | Reset | yes | `pebble/apps/common/system/fw_reset.c` |
| `0x07d6` | App log | | `pebble/apps/common/services/app_log_endpoint/service.c` |
| `0x1389` | Factory registry | yes | `pebble/apps/common/services/registry_endpoint/service.c` |
| `0x1771` | App fetch | | `pebble/apps/common/services/app_fetch_endpoint/service.c` |
| `0x1a7a` | Data logging | | `pebble/apps/common/services/data_logging/dls_endpoint.c` |
| `0x1f40` | Screenshot | | `pebble/apps/common/services/compositor/screenshot_pp.c` |
| `0x2328` | Get Bytes | yes | `pebble/apps/common/services/get_bytes/get_bytes.c` |
| `0x2710` | Audio | | `pebble/apps/common/services/audio_endpoint/service.c` |
| `0x2af8` | Voice | | `pebble/apps/common/services/voice_endpoint/service.c` |
| `0x2cb0` | Timeline action | | `pebble/apps/common/services/timeline/actions_endpoint.c` |
| `0xabcd` | App order | | `pebble/apps/common/services/app_order_endpoint/service.c` |
| `0xb1db` | BlobDB | | `pebble/apps/common/services/blob_db/endpoint.c` |
| `0xb2db` | BlobDB v2 | | `pebble/apps/common/services/blob_db/endpoint2.c` |
| `0xbeef` | Put Bytes | yes | `pebble/apps/common/services/put_bytes/put_bytes.c` |
| `0xcafe` | Poll remote | | `pebble/apps/common/services/poll_remote/service.c` |
| `0xcaff` | xsbug | | `pebble/apps/common/applib/moddable/moddable.c`, with moddable |
| `0xf00d` | Remote input | yes | `pebble/apps/common/services/remote_input/service.c` |

The watch sends on any endpoint, including ones it does not receive on.

(pp-meta)=
## Meta endpoint

The watch answers a message it cannot take on the meta endpoint, and drops
its payload:

| Offset | Size | Field |
|---|---|---|
| 0 | 1 | Error |
| 1 | 2 | Endpoint ID of the message, big endian |

| Error | Value | Meaning |
|---|---|---|
| Unhandled | `0xdc` | No such endpoint in this firmware |
| Corrupted | `0xd0` | A malformed message; the response is the error byte alone |

Messages the watch accepts but has no room for, such as a large message while
the kernel heap is short, are dropped without a response.

(pp-version)=
## Version and capabilities

As soon as a session opens, the watch asks the phone for its version on the
remote version endpoint, `0x0011`. The phone's answer sets the session's
capabilities, which code checks before using features the phone may lack.
A transport that knows its peer up front, the console, sets capabilities
when it opens the session, and the answer replaces them.

```{mermaid}
sequenceDiagram
  participant W as Watch
  participant P as Phone
  Note over W: session opens
  W->>P: 0x0011 [0x00] version request
  P->>W: 0x0011 [0x01, response]
  Note over W: set capabilities,<br/>PBL_PP_SESSION_CAPABILITIES,<br/>remote_app_info_chan (system only)
```

The phone asks for the watch's versions the same way, on the system version
endpoint, `0x0010`.

The response comes in three versions, told apart by their length. Each
extends the previous one:

| Field | Size | Since | |
|---|---|---|---|
| Library version | 4 | v1 | Deprecated |
| Session capabilities | 4 | v1 | Deprecated |
| Platform | 4 | v1 | Big endian; bits 0-2 are the phone OS |
| Response version | 1 | v2 | 2 |
| Major, minor, bugfix | 3 | v2 | Version of the mobile app |
| Protocol capabilities | 4 or 8 | v3 | Little endian bit field. Ignore a partial upper word. |

The 1.x Android app repeats its response, so a v1 response may be as long as a
v2 one; it then has no capabilities. A response shorter than v1 is ignored.

The phone OS, `enum pbl_pp_remote_os`, is unknown (0), iOS (1), Android
(2), macOS (3), Linux (4) or Windows (5). It reaches the rest of the firmware
through `remote_app_info_chan`.

### Capabilities

The app syscall ABI uses `enum pbl_pp_capability` for bits 0–31.
`enum pbl_pp_extended_capability` names bits 32–63 in the same 64-bit mask.
Use `pbl_pp_session_has_capability()` for the low bits and
`pbl_pp_session_has_extended_capability()` for the high bits.
`struct pbl_pp_capabilities` lays out both as the phone sends them.

| Bit | Capability | Phone supports |
|---|---|---|
| 0 | `PBL_PP_CAP_RUN_STATE` | The app run state endpoint |
| 1 | `PBL_PP_CAP_INFINITE_LOG_DUMPING` | Log dumps of any length |
| 2 | `PBL_PP_CAP_EXTENDED_MUSIC` | The extended music service |
| 3 | `PBL_PP_CAP_EXTENDED_NOTIFICATIONS` | The extended notification service |
| 4 | `PBL_PP_CAP_LANGUAGE_PACK` | Language pack installation |
| 5 | `PBL_PP_CAP_APP_MESSAGE_8K` | 8 KiB AppMessage buffers |
| 6 | `PBL_PP_CAP_ACTIVITY_INSIGHTS` | Activity insights |
| 7 | `PBL_PP_CAP_VOICE_API` | The voice API |
| 8 | `PBL_PP_CAP_SEND_TEXT` | Sending text |
| 9 | `PBL_PP_CAP_NOTIFICATION_FILTERING` | Notification filtering |
| 10 | `PBL_PP_CAP_UNREAD_COREDUMP` | Fetching unread core dumps |
| 11 | `PBL_PP_CAP_WEATHER_APP` | The weather app |
| 12 | `PBL_PP_CAP_REMINDERS_APP` | The reminders app |
| 13 | `PBL_PP_CAP_WORKOUT_APP` | The workout app |
| 14 | `PBL_PP_CAP_SMOOTH_FW_INSTALL_PROGRESS` | Smooth firmware install progress |
| 17 | `PBL_PP_CAP_IMAGING` | Serving images on the imaging endpoint |
| 23 | `PBL_PP_CAP_SETTINGS_SYNC` | Syncing settings through BlobDB |
| 26 | `PBL_PP_CAP_NOTIFICATION_WINDOW_STATE` | Tracking which notification the watch shows |
| 31 | `PBL_PP_CAP_TIME64` | 64-bit times |
| 32 | `PBL_PP_CAP_CHAT_HISTORY` | Chat history |

The Bluetooth service caches the system session's capabilities, so that code
can check them while the phone is away. The `app_session` service caches the
capabilities of each app's phone counterpart in the same way.

(pp-chat-history)=
## Chat history

Both peers advertise bit 32. Without it, Chat retains the existing Send Text
path, including contact favourites and canned responses. While offline the
watch uses the last phone capabilities. When history sync is disabled, the
phone keeps bit 32 set, clears Chats, ChatMessages and Networks, and returns
success for AppOpened. The watch still shows contact favourites.

All integers below are little endian. Times are signed 64-bit UTC milliseconds
since 1970. UUIDs are 16 raw bytes. An attribute list starts with a one-byte
count. Each entry has a one-byte ID, a two-byte byte length and that many
bytes. Text is UTF-8 without a terminator. Version 1 is the first version.
Later versions may append fields. Ignore unknown tails, flags and attributes.

### BlobDB window

Each value starts with a version byte and ends with an attribute list.
The fields between them are listed in wire order. The phone writes only
changes, in any order. The watch ignores orphan messages and derives the
inbox order and previews from the newest message in each chat.

| DB | Key | Fields | Attributes |
|---|---|---|---|
| 0x0F Networks | u8 | none | Title (1, up to 32 bytes), optional Icon (54, u8, 1 SMS or 2 iMessage), Actions (55, u8 count then u8 IDs, see below) |
| 0x0D Chats | UUID | network u8, flags u8 (1 group, 2 can send), unread u16 | Title (1, up to 64 bytes), optional Contact (56, favourite UUID), Avatar (57, u32 source hash) |
| 0x0E ChatMessages | UUID | chat UUID, time, flags u8 (1 outgoing, 2 truncated, bits 2 to 4 status) | Body (3, up to 512 bytes), Sender (12, up to 64 bytes), Photos (58), Reactions (60, text up to 64 bytes), Quote (62, up to 64 bytes of the message it answers, with its sender) |

An outgoing message's status is 0 unknown, 1 sent, 2 delivered, 3 seen or
4 not sent. The watch shows it below the newest message only.

Photos holds a u8 count up to five. Each entry is a u8 length followed
by original width and height as u16s and any extensions. A message needs
text or a photo. The phone maintains 20 chats with 10 messages each.
Sort by time, then unsigned UUID bytes. The watch marks a chat as read
when it is opened or used, if its network has that action.

Actions lists what the watch may offer for a network: 1 react, 2 edit,
3 delete, 4 archive, 5 send a GIF, 6 mark as read, 7 mark as unread. The
watch hides the rest.

### Requests and responses

The header is command u8, version u8, request ID u16. An attribute list
follows the fields even when empty. Reply with the same ID on the same
session. Only NotificationPosted uses ID zero. The watch sends at most
656 bytes and accepts 2044 bytes. Never retry a send automatically.

| Command | Fields and attributes | Reply | Timeout |
|---|---|---|---|
| 01 AppOpened | none, on launch and reconnect | Result | 40 s |
| 02 GetMessages | chat UUID, exclusive cursor (time, message UUID), max u8. Use INT64_MAX for newest | Messages | 10 s |
| 03 GetFullText | message UUID | Messages, one row with packet-sized Body | 10 s |
| 04 Send | new message UUID, target kind u8 (0 chat or 1 contact), target UUID, Body up to 615 bytes, optional ReplyTo (61, UUID of the message it quotes), left out if it does not fit | Result | 40 s |
| 05 Search | Title | Chats | 10 s |
| 06 FindChat | notification time, App ID (32), Title, Subtitle (2), Body shortened at a UTF-8 boundary | Chats or Result | 40 s |
| 07 NotificationPosted | App ID only, com.apple.MobileSMS on live ANCS posts | none | — |
| 08 Act | action u8, chat UUID, message UUID (zero for 4, 6 and 7), Body with the emoji or the new text | Result | 40 s |
| 09 Words | Title with the keys typed, Subtitle with the swipe path in hex, Body with the text before them | Result, Body holding up to three words, one per line | 10 s |
| 0A Gifs | chat UUID, Title | Messages, rows with one photo and no text | 10 s |
| 84 OpenChat (phone initiates) | chat UUID, u16 record size, chat record, Body draft up to 512 bytes | Result after display | 10 s |

Messages (0x81) starts with a has-more byte. Both Messages and Chats
(0x82, up to 20 results) then give a u8 count and entries consisting of
a u16 length covering the UUID and the corresponding BlobDB value.
Keep pages, full text and search results in memory only. A matching
BlobDB message UUID confirms a send even after a timeout or disconnect.
With history sync disabled the phone never writes that row. The watch
treats a successful Send Result as confirmation if all three history
databases are empty at that point. If any contains a record or cannot be
read, the watch still waits for the matching message.

A reaction equal to the user's own removes it. The phone writes the
changed or removed records through BlobDB. To send a GIF, the message UUID
is the one its row had in the reply to Gifs.

Result (0x83) carries one byte. Codes 0–5 indicate success, unsupported,
missing, failure, setup required and missing permission. Treat other codes
as failures. An unconfirmed send may have reached the network.

A Generic notification action that carries attribute 59 archives that chat.
The watch shows it in place of Dismiss.

Notification action 0x15 is local. When Android includes the chat UUID in
attribute 59, the watch opens that chat and briefly waits for a missing row.
If the phone has not matched the notification yet, Android omits attribute
59. The watch sends FindChat with an empty App ID. Messages on iOS uses
FindChat with `com.apple.MobileSMS`. Both send the notification timestamp,
title, subtitle and body. A missing match (Result 2) leaves the inbox open.

On imaging endpoint
0x35 the request header is followed by the chat UUID for type 2 (avatar),
or the message UUID and a zero-based u8 index for type 3 (photo). Echo the
type in the response flags. Cache avatars by UUID and hash. Photos are
transient. Limit each type to one transfer, 300 pixels per side and
40 KiB of decoded data. Flint accepts the same records but never requests
Chat images. It shows initials for avatars and a text label for photos,
keeping captions intact.
