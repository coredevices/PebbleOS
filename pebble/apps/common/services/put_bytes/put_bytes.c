/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <string.h>

#include <pbl/kernel/assert.h>
#include <pbl/kernel/compiler.h>
#include <pbl/kernel/fatal.h>
#include <pbl/kernel/irq.h>
#include <pbl/kernel/malloc.h>
#include <pbl/kernel/mutex.h>
#include <pbl/kernel/sem.h>
#include <pbl/kernel/time.h>
#include <pbl/kernel/types.h>
#include <pbl/kernel/work.h>
#include <pbl/logging/logging.h>
#include <pbl/pp/endpoint.h>
#include <pbl/pp/send.h>
#include <pbl/pp/session.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>
#include <pbl/util/testing.h>

#include <pebble/boot/bootbit.h>
#include <pebble/core/comm_session.h>
#include <pebble/core/event_loop.h>
#include <pebble/core/pebble_tasks.h>
#include <pebble/resource/resource_storage_file.h>
#include <pebble/services/app_fetch_endpoint.h>
#include <pebble/services/firmware_update.h>
#include <pebble/services/prf_update.h>
#include <pebble/services/process_management/app_storage.h>
#include <pebble/services/put_bytes/put_bytes.h>
#include <pebble/services/put_bytes/put_bytes_storage.h>
#include <pebble/services/system_message.h>
#include <pebble/system/firmware_storage.h>
#include <pebble/system/panic.h>

PBL_LOG_MODULE_DEFINE(service_put_bytes, CONFIG_SERVICE_PUT_BYTES_LOG_LEVEL);

typedef enum {
  PutBytesIdle = 0x00,
  PutBytesInit = 0x01,
  PutBytesPut = 0x02,
  PutBytesCommit = 0x03,
  PutBytesAbort = 0x04,
  PutBytesInstall = 0x05,
  NumPutBytesCommands
} PutBytesCommand;

typedef struct PBL_PACKED {
  uint32_t init_req_magic;
  uint32_t append_offset;
} InitRequestExtraInfo;

typedef struct PBL_PACKED {
  PutBytesCommand cmd : 8;
  uint32_t total_size;
  PutBytesObjectType type : 7;
  bool has_cookie : 1;
  union {
    struct {
      const uint8_t index; ///< The 0-indexed position for 'banked' objects.
      char filename[];
    };
    uint32_t cookie;
  };
  //! Optionally followed by InitRequestExtraInfo, at the end of the message since 'filename' is
  //! variable length
} InitRequest;

typedef struct PBL_PACKED {
  PutBytesCommand cmd : 8;
  uint32_t token;
} SharedHeader;

typedef struct PBL_PACKED {
  SharedHeader header;
  uint32_t length;
  uint8_t data[];
} PutRequest;

typedef struct PBL_PACKED {
  SharedHeader header;
  uint32_t crc;
} CommitRequest;

typedef struct PBL_PACKED {
  SharedHeader header;
} AbortRequest;

typedef struct PBL_PACKED {
  SharedHeader header;
} InstallRequest;

static const uint32_t PUT_TIMEOUT_MS = 30000;

//! @note The 2044 bytes is historically the size of the biggest allowable chunk of data with the
//! "Put" request message. There is no fundamental reason why this could not be bigger, but today
//! there is no way to communicate the maximum allowable chunk size, it's been hard-coded in the
//! clients (i.e. mobile app, libpebble, ...) so it would require a protocol change / extension
//! to increase this. We could experiment with increasing this in the future for slightly faster
//! object transfers (less time spent ACK'ing).
static const size_t PUT_BYTES_PP_BUFFER_SIZE = (2044 + sizeof(PutRequest));

typedef enum {
  ResponseAck = 0x01,
  ResponseNack = 0x02,
  NumResponseCodes
} ResponseCode;

#define MAX_BATCHED_PB_PUT_OPS 3

typedef struct {
  uint8_t *buffer;
  uint32_t request_length;
} PutBytesJob;

typedef struct {
  bool enable_preack;
  bool need_to_ack_later;
  bool process_scheduled;
  uint8_t num_allocated_pb_jobs;
  PutBytesJob job[MAX_BATCHED_PB_PUT_OPS];
  uint8_t read_idx;
  uint8_t num_ops_pending;
} PutBytesPendingJobs;

typedef struct {
  uint32_t token;
  PutBytesObjectType type;
  bool has_cookie;
  uint32_t index;
  PutBytesCommand current_command;
  bool is_success;

  uint32_t total_size;
  uint32_t append_offset;
  uint32_t remaining_bytes;
  PutBytesStorage storage;

  //! the time in ticks at which the put bytes init request completed
  uint64_t start_ticks;
  //! Holds PB commands. Will enqueue multiple PutRequests when pre-acking is enabled
  PutBytesPendingJobs pb_pending_jobs;

  //! Storage for the Pebble protocol receiver:
  struct {
    //! Backing storage for the received Put Bytes message. This buffer points to one of the buffers
    //! allocated within `pb_pending_jobs`
    uint8_t *buffer;

    //! The length in bytes of the message in `buffer`. When the message is handled, this must
    //! be reset to 0, to indicate no message is pending processing.
    uint32_t length;

    //! The position into `buffer` where to write the next received Pebble Protocol data.
    uint32_t pos;

    //! True if the message should be NACK'd without even processing it.
    //! This field should only be accessed from BT02 and therefore requires no locking.
    bool should_nack;
  } receiver;
} PutBytesState;

static PutBytesState s_pb_state;

static struct InstallableObject {
  uint32_t token;
  //! The type of the installable object.
  //! Also doubles as a marker for whether this object type has been committed recently,
  //! see prv_set_fw_update_bootbits_if_completed()
  PutBytesObjectType type;
  uint32_t index;
} s_ready_to_install[NumObjects];

//! A normal firmware waits in the slot a recovery transfer would erase.
static bool s_fw_install_pending;

static PBL_SEM_DEFINE(s_pb_semaphore, 1, 1);

//! Guards the receiver and the job buffers. The receiver runs on the Bluetooth stack or Main and
//! only ever holds it briefly, so it never waits behind the storage work done under
//! s_pb_semaphore. Taken after s_pb_semaphore when both are needed.
static PBL_MUTEX_DEFINE(s_receiver_lock);

static void prv_timer_work(struct pbl_work *work);
static PBL_DELAYED_WORK_DEFINE(s_timer, prv_timer_work);
//! The timer is waiting for an Init rather than for the next message of a transfer
static bool s_timer_expects_init;

//! Marks that the receiver state is now free to use
static void prv_receiver_reset(void);

static void prv_send_response(ResponseCode code, uint32_t token);

static void prv_lock_pb_job_state(void) {
  pbl_irq_lock();
}

static void prv_unlock_pb_job_state(void) {
  pbl_irq_unlock();
}

//! Simply returns the next free buffer from the PB jobs array. Returns NULL if none are available
static uint8_t *prv_get_next_pb_job_buffer(void) {
  PutBytesPendingJobs *put_jobs = &s_pb_state.pb_pending_jobs;

  uint8_t write_idx, jobs_pending;
  bool enable_preack;
  prv_lock_pb_job_state();
  {
    write_idx = (put_jobs->read_idx + put_jobs->num_ops_pending) % put_jobs->num_allocated_pb_jobs;
    enable_preack = put_jobs->enable_preack;
    jobs_pending = put_jobs->num_ops_pending;
  }
  prv_unlock_pb_job_state();

  // If pre-acking is disabled, only one request can be in flight at any given time!
  if (!enable_preack && (jobs_pending > 0)) {
    return nullptr;
  }

  if (jobs_pending == put_jobs->num_allocated_pb_jobs) {
    return nullptr; // Remote has sent data without us ACKing the previous payload!
  }

  return put_jobs->job[write_idx].buffer;
}

//! Marks the PB job as written to
static void prv_finalize_pb_job(void) {
  PutBytesPendingJobs *put_jobs = &s_pb_state.pb_pending_jobs;

  PutBytesJob *job;
  prv_lock_pb_job_state();
  {
    PBL_ASSERTN(put_jobs->num_ops_pending != put_jobs->num_allocated_pb_jobs);
    uint8_t write_idx =
        (put_jobs->read_idx + put_jobs->num_ops_pending) % put_jobs->num_allocated_pb_jobs;
    job = &put_jobs->job[write_idx];
    job->request_length = s_pb_state.receiver.length;
    put_jobs->num_ops_pending++;
  }
  prv_unlock_pb_job_state();
}

//! Frees up 'num_jobs' in the put_jobs array
static void prv_mark_pb_jobs_complete(size_t num_jobs) {
  prv_lock_pb_job_state();
  {
    PutBytesPendingJobs *put_jobs = &s_pb_state.pb_pending_jobs;
    PBL_ASSERTN(num_jobs <= put_jobs->num_ops_pending);
    put_jobs->num_ops_pending -= num_jobs;
    put_jobs->read_idx = (put_jobs->read_idx + num_jobs) % put_jobs->num_allocated_pb_jobs;
  }
  prv_unlock_pb_job_state();
}

//! Only to be called by prv_receiver_write() when a new PutBytesPut starts to roll in
static void prv_pre_ack_if_space_in_put_job_queue(void) {
  PutBytesPendingJobs *put_jobs = &s_pb_state.pb_pending_jobs;

  PBL_ASSERTN(s_pb_state.receiver.buffer[0] == PutBytesPut);

  bool pre_ack = false;
  prv_lock_pb_job_state();
  {
    if (put_jobs->enable_preack) {
      // Don't Pre-Ack if the payload that is arriving will fill our job queue
      pre_ack = ((put_jobs->num_ops_pending + 1) < put_jobs->num_allocated_pb_jobs);
    }
    put_jobs->need_to_ack_later = !pre_ack;
  }
  prv_unlock_pb_job_state();

  if (pre_ack) {
    prv_send_response(ResponseAck, s_pb_state.token);
  } else if (put_jobs->enable_preack) {
    PBL_LOG_DBG("Not enough buffer room to pre-ack PB packet");
  }
}

static void prv_deinit_put_job_queue(void) {
  PutBytesPendingJobs *put_jobs = &s_pb_state.pb_pending_jobs;
  for (int i = 0; i < MAX_BATCHED_PB_PUT_OPS; i++) {
    pbl_free(put_jobs->job[i].buffer);
    put_jobs->job[i].buffer = nullptr;
  }
}

static bool prv_init_put_job_queue_if_necessary(void) {
  PutBytesPendingJobs *put_jobs = &s_pb_state.pb_pending_jobs;

  // Things are already initialized if at least the first job buffer is non-NULL
  if (put_jobs->job[0].buffer != nullptr) {
    return true;
  }

  put_jobs->enable_preack = true;

  int i;
  for (i = 0; i < MAX_BATCHED_PB_PUT_OPS; i++) {
    // Note: If heap pressure becomes an issue, we could also consider only
    // using pre-acking if there is a certain amount of space free in the heap
    uint8_t *buffer = (uint8_t *)pbl_zalloc(PUT_BYTES_PP_BUFFER_SIZE);
    if (!buffer) {
      if (i == 0) {
        PBL_LOG_ERR("Not enough memory to service PB request, abort!");
        prv_deinit_put_job_queue();
        return false;
      }
      if (i == 1) {
        PBL_LOG_DBG("Not enough memory for PB pre-ack, falling back to legacy mode");
        put_jobs->enable_preack = false;
        break;
      } else {
        break;
      }
    }
    put_jobs->job[i].buffer = buffer;
  }
  put_jobs->num_allocated_pb_jobs = i;
  return true;
}

void put_bytes_set_response_time(enum pbl_bt_response_time_state state, uint16_t timeout_secs) {
  static struct pbl_bt_responsiveness_req s_req;

  pbl_pp_session_set_responsiveness(pbl_pp_session_get_system(), &s_req, state, timeout_secs);
}

static void prv_send_nack_from_sys_work(void *data) {
  const uint32_t token = (uintptr_t)data;
  prv_send_response(ResponseNack, token);
}

static void prv_add_nack_system_callback(uint32_t token) {
  pbl_sys_work_call(prv_send_nack_from_sys_work, (void *)(uintptr_t)token);
}

static void prv_add_nack_no_token_system_callback(void) {
  prv_add_nack_system_callback(0);
}

static void prv_report_on_main(void *data) {
  const struct put_bytes_report *report = data;

  if (launcher_panic_get_current_error()) {
    return;
  }

  firmware_update_handle_put_bytes(report);
#ifdef CONFIG_SERVICE_APP_FETCH_ENDPOINT
  app_fetch_handle_put_bytes(report);
#endif
}

static void prv_report(const struct put_bytes_report *report) {
  main_work_call_copy(prv_report_on_main, report, sizeof(*report));
}

static void prv_cleanup(void) {
  PBL_LOG_DBG("Put bytes cleanup. Tok: %" PRIu32, s_pb_state.token);

  pbl_mutex_lock(&s_receiver_lock, PBL_FOREVER);
  prv_deinit_put_job_queue();
  s_pb_state.receiver = (typeof(s_pb_state.receiver)){};
  pbl_mutex_unlock(&s_receiver_lock);

  pbl_delayed_work_cancel(&s_timer);

  pb_storage_deinit(&s_pb_state.storage, s_pb_state.is_success);

  // Stay at PBL_BT_RESPONSE_TIME_MIN for a bit so that we don't force a quick transition between
  // Min -> Max -> Min. The Dialog chip would disconnect with reasons 0x1f. Also, it doesn't really
  // make sense to transition for just 2 seconds anyways. However, during an App/File install
  // PutBytes, we will stay at Min for an extra 10 seconds after the entire transaction is
  // completed. Marginal power hit, but shouldn't happen often since PutBytes itself doesn't
  // happen too often.
  put_bytes_set_response_time(PBL_BT_RESPONSE_TIME_MIN, 10);

  prv_report(&(struct put_bytes_report){
    .type = PUT_BYTES_REPORT_CLEANUP,
    .object_type = s_pb_state.type,
    .has_cookie = s_pb_state.has_cookie,
    .progress_percent = 0,
    .total_size = s_pb_state.total_size,
    .failed = !s_pb_state.is_success,
  });

  // NOTE: Preserve the type field because that is checked by the install handler after we
  //  cleanup (cleanup is called after a commit).
  PutBytesObjectType type = s_pb_state.type;
  pbl_mutex_lock(&s_receiver_lock, PBL_FOREVER);
  s_pb_state = (PutBytesState){.type = type};
  pbl_mutex_unlock(&s_receiver_lock);
}

static void prv_cleanup_from_sys_work(void *data) {
  pbl_sem_take(&s_pb_semaphore, PBL_FOREVER);
  prv_cleanup();
  pbl_sem_give(&s_pb_semaphore);
}

static void prv_cleanup_async(void) {
  pbl_sys_work_call(prv_cleanup_from_sys_work, nullptr);
}

static void prv_fail(uint32_t token) {
  prv_cleanup_async();
  prv_add_nack_system_callback(token);
}

static void prv_transfer_timeout(void) {
  PBL_LOG_WRN("Put bytes Tok: %" PRIu32 " timed out after %" PRIu32 "ms, cleaning up.",
              s_pb_state.token, PUT_TIMEOUT_MS);
  prv_cleanup_async();
}

static bool prv_has_valid_fw_update_state_for_object_type(PutBytesObjectType type) {
#ifdef CONFIG_FS
  // Files come through here too: firmware objects need an update in progress
  if (!firmware_update_is_in_progress()) {
    bool is_fw_update_object =
        (type == ObjectFirmware || type == ObjectRecovery || type == ObjectSysResources);
    if (is_fw_update_object) {
      PBL_LOG_ERR("Cannot handle object type=<0x%x> when not in FW update mode", type);
      return false;
    }
  }
#endif
  return true;
}

static bool prv_has_invalid_fw_update_state(const PutBytesCommand command) {
  if (command == PutBytesAbort || command == PutBytesInit) {
    return false;
  }
  // Check only for Put, Commit, Install
  return !prv_has_valid_fw_update_state_for_object_type(s_pb_state.type);
}

static unsigned int prv_get_progress_percent(void) {
  return ((s_pb_state.total_size - s_pb_state.remaining_bytes) * 100) / (s_pb_state.total_size);
}

static void prv_send_response(ResponseCode code, uint32_t token) {
  struct {
    uint8_t response_code;
    uint32_t token;
  } PBL_PACKED msg = {.response_code = code, .token = pbl_cpu_to_be32(token)};

  bool success = 0 == pbl_pp_send(pbl_pp_session_get_system(), PBL_PP_ENDPOINT_PUT_BYTES,
                                  (uint8_t *)&msg, sizeof(msg), PBL_PP_DEFAULT_TIMEOUT_MS);
  if (!success) {
    PBL_LOG_WRN("PutBytes timeout sending response");
  }
}

static void prv_cleanup_and_send_response_with_token(ResponseCode code, uint32_t token) {
  // We want to cleanup first before sending the response so that we tell the phone that we're
  // ready for the next message after we've done all of our housekeeping. The caller saves the
  // token it wants echoed, as prv_cleanup clears the transfer state.
  prv_cleanup();
  prv_send_response(code, token);
}

static void prv_cleanup_and_send_response(ResponseCode code) {
  prv_cleanup_and_send_response_with_token(code, s_pb_state.token);
}

static bool prv_commit_object(uint32_t crc) {
  if (s_pb_state.type == ObjectRecovery && s_pb_state.remaining_bytes != 0) {
    return false;
  }

#ifndef CONFIG_BOOT_PBLBOOT
  if (s_pb_state.type == ObjectFirmware || s_pb_state.type == ObjectRecovery) {
    FirmwareDescription fw_descr = {
      .description_length = sizeof(FirmwareDescription),
      .firmware_length = s_pb_state.total_size + s_pb_state.append_offset,
      .checksum = crc
    };
    uint32_t checksum;
    int ret;

    ret = pb_storage_calculate_crc(&s_pb_state.storage, PutBytesCrcType_CRC32, &checksum);
    if (ret != 0) {
      PBL_LOG_ERR("PutBytes firmware CRC failed: %d", ret);
      return false;
    }
    fw_descr.checksum = checksum;
    ret =
        pb_storage_write(&s_pb_state.storage, 0, (uint8_t *)&fw_descr, sizeof(FirmwareDescription));
    if (ret < 0) {
      PBL_LOG_ERR("Could not write the firmware description (%d)", ret);
      return false;
    }
  }
#endif

#ifdef CONFIG_SERVICE_PRF_UPDATE_INSTALL
  if (s_pb_state.type == ObjectRecovery &&
      !prf_update_validate(s_pb_state.storage.current_offset)) {
    PBL_LOG_WRN("Invalid recovery firmware transfer");
    return false;
  }
#endif

  struct InstallableObject *o = s_ready_to_install + (s_pb_state.type - 1);
  o->token = s_pb_state.token;
  o->type = s_pb_state.type;
  o->index = s_pb_state.index;

  return true;
}

static void prv_finish_fw_update_if_completed(void) {
  if (s_ready_to_install[ObjectFirmware - 1].type != ObjectFirmware ||
      s_ready_to_install[ObjectSysResources - 1].type != ObjectSysResources) {
    return; // Haven't received both FW and System Resources yet
  }
  PBL_LOG_DBG("Got both FW bin and sys resources!");

  s_ready_to_install[ObjectFirmware - 1].type = 0;
  s_ready_to_install[ObjectSysResources - 1].type = 0;

  (void)bootbit_set(BOOTBIT_NEW_FW_AVAILABLE);
  s_fw_install_pending = true;
}

static void prv_do_install(uint32_t token) {
  struct InstallableObject *o = nullptr;
  for (int i = 0; i < NumObjects; ++i) {
    if (s_ready_to_install[i].token == token) {
      o = &s_ready_to_install[i];
      break;
    }
  }

  if (token == 0 || o == nullptr) {
    PBL_LOG_ERR("Token does not exist; got 0x%" PRIx32, token);
    // The install's own token, not s_pb_state.token: the commit that precedes an install has
    // already cleaned the transfer state up, so that one is zero by now.
    prv_cleanup_and_send_response_with_token(ResponseNack, token);
    return;
  }

  PBL_LOG_DBG("PutBytes install CB. Tok: %" PRIu32 ", type: %d", token, o->type);

  switch (o->type) {
    case ObjectFirmware:
    case ObjectSysResources:
      prv_finish_fw_update_if_completed();
      break;
    case ObjectRecovery:
      if (bootbit_set(BOOTBIT_NEW_PRF_AVAILABLE) != 0) {
        prv_cleanup_and_send_response_with_token(ResponseNack, token);
        return;
      }
      break;
    default:
      break;
  }

  o->token = 0;
  s_pb_state.is_success = true;
  PBL_LOG_VERBOSE("Installation succeeded!");

  prv_mark_pb_jobs_complete(1);
  // Clean up the current command state before sending an ACK
  prv_cleanup_and_send_response_with_token(ResponseAck, token);
}

static void prv_do_abort(void) {
  PBL_LOG_DBG("PutBytes abort CB. Tok: %" PRIu32 ".", s_pb_state.token);
  prv_mark_pb_jobs_complete(1);
  prv_cleanup_and_send_response(ResponseAck);
}

static bool prv_has_invalid_token(const PutBytesCommand command, uint32_t request_token) {
  if (command == PutBytesInit || command == PutBytesInstall) {
    return false;
  }
  if (s_pb_state.token != request_token) {
    PBL_LOG_ERR("%d: Token does not match; got 0x%" PRIx32 ", expected 0x%" PRIx32, command,
                request_token, s_pb_state.token);
    return true;
  }
  return false;
}

static size_t prv_expected_minimum_length_by_command(const PutBytesCommand command) {
  switch (command) {
    case PutBytesInit:
      return offsetof(InitRequest, index);
    case PutBytesPut:
      return sizeof(PutRequest);
    case PutBytesCommit:
      return sizeof(CommitRequest);
    case PutBytesAbort:
      return sizeof(AbortRequest);
    case PutBytesInstall:
      return sizeof(InstallRequest);
    default:
      pbl_panic();
  }
}

static bool prv_has_invalid_request_length(const PutBytesCommand command, uint32_t actual_length) {
  const size_t expected_length = prv_expected_minimum_length_by_command(command);
  const bool has_invalid_length = (actual_length < expected_length);
  if (has_invalid_length) {
    PBL_LOG_ERR("Invalid message length for command %" PRIu32 "; expected=%" PRIu32
                ", actual=%" PRIu32,
                (uint32_t)command, (uint32_t)expected_length, (uint32_t)actual_length);
  }
  return has_invalid_length;
}

static bool prv_is_object_allowed(PutBytesObjectType type) {
#ifdef CONFIG_SERVICE_PRF_UPDATE_INSTALL
  if ((type == ObjectRecovery || type == ObjectFirmware) &&
      bootbit_test(BOOTBIT_NEW_PRF_AVAILABLE)) {
    return false;
  }
  if (type == ObjectRecovery && s_fw_install_pending) {
    PBL_LOG_WRN("Can't stage a recovery firmware over a pending firmware update");
    return false;
  }
#endif
  switch (type) {
    case ObjectFirmware:
    case ObjectSysResources:
      return true;
    case ObjectRecovery:
#ifdef CONFIG_SERVICE_PRF_UPDATE_INSTALL
      return true;
#else
      PBL_LOG_WRN("Can't install a recovery firmware");
      return false;
#endif
    default:
#ifdef CONFIG_FS
      return true;
#else
      PBL_LOG_WRN("Can't update Object Type %u without a filesystem", type);
      return false;
#endif
  }
}

static bool prv_is_init_object_type_invalid(PutBytesObjectType type) {
  if (type == 0 || type >= NumObjects) {
    PBL_LOG_ERR("Invalid object type, got 0x%x", type);
    return true;
  }
  if (!prv_is_object_allowed(type)) {
    return true;
  }
  if (!prv_has_valid_fw_update_state_for_object_type(type)) {
    PBL_LOG_ERR("Not in FW update state");
    return true;
  }
  return false;
}

static bool prv_parse_init_index(const InitRequest *init_request, uint32_t *index_out) {
  if (init_request->has_cookie) {
    // Currently cookie is only used with the app fetch endpoint. This app fetch will send a cookie
    // along with the message, and when put_bytes is done later my the mobile apps, it will send
    // the same cookie back in the Init message.

    *index_out = pbl_be32_to_cpu(init_request->cookie);
  } else {
    // legacy putbytes requests, bank numbers
    if (init_request->index >= MAX_APP_BANKS) {
      PBL_LOG_ERR("Attempting to put byte in invalid bank #%d", init_request->index);
      return false;
    }

    *index_out = init_request->index + 1;
  }
  return true;
}

static void prv_start_timer(uint32_t timeout_ms, bool expects_init) {
  pbl_delayed_work_cancel(&s_timer);
  s_timer_expects_init = expects_init;
  pbl_delayed_work_reschedule(&pbl_sys_workq_high, &s_timer, PBL_MSEC(timeout_ms));
}

static bool prv_setup_storage_for_init_request(const InitRequest *request, uint32_t index) {
  PutBytesStorageInfo *storage_info = nullptr;

  switch (request->type) {
#ifdef CONFIG_FS
    case ObjectFile: {
      storage_info =
          pbl_malloc_check(sizeof(PutBytesStorageInfo) + sizeof("/") + strlen(request->filename));
      strcpy(storage_info->filename, "/");
      strcat(storage_info->filename, request->filename);
      break;
    }
    case ObjectWatchApp:
    case ObjectWatchWorker: {
      PebbleTask task = (request->type == ObjectWatchApp) ? PebbleTask_App : PebbleTask_Worker;
      char filename[APP_FILENAME_MAX_LENGTH + 1];
      app_storage_get_file_name(filename, sizeof(filename), index, task);
      storage_info = pbl_malloc_check(sizeof(PutBytesStorageInfo) + strlen(filename) + 1);
      strcpy(storage_info->filename, filename);
      break;
    }
    case ObjectAppResources: {
      char filename[APP_RESOURCE_FILENAME_MAX_LENGTH + 1];
      // The +1 is to make up for the fact that app banks start at 0, res banks start at 1. Fixing
      // in D641
      resource_storage_get_file_name(filename, sizeof(filename), index);
      storage_info = pbl_malloc_check(sizeof(PutBytesStorageInfo) + strlen(filename) + 1);
      strcpy(storage_info->filename, filename);
      break;
    }
#else
    case ObjectFile:
    case ObjectWatchApp:
    case ObjectWatchWorker:
    case ObjectAppResources:
      return false;
#endif
    case ObjectFirmware:
    case ObjectRecovery:
    case ObjectSysResources:
      if (request->type == ObjectSysResources) {
        s_ready_to_install[ObjectSysResources - 1] = (struct InstallableObject){};
      } else {
        // A firmware transfer invalidates both tokens because the storage is shared.
        s_ready_to_install[ObjectFirmware - 1] = (struct InstallableObject){};
        s_ready_to_install[ObjectRecovery - 1] = (struct InstallableObject){};
      }
      [[fallthrough]];
    default: {
      storage_info = pbl_malloc_check(sizeof(PutBytesStorageInfo));
      storage_info->index = request->index;
    }
  }

  const bool success = pb_storage_init(&s_pb_state.storage, s_pb_state.type, s_pb_state.total_size,
                                       storage_info, s_pb_state.append_offset);
  pbl_free(storage_info);
  return success;
}

static void prv_do_init(void) {
  bool success = false;

  InitRequest *request = (InitRequest *)s_pb_state.receiver.buffer;

  if (prv_is_init_object_type_invalid(request->type)) {
    goto exit;
  }

  uint32_t index;
  if (!prv_parse_init_index(request, &index)) {
    goto exit;
  }

  uint32_t append_offset = 0;
  if (s_pb_state.receiver.length > sizeof(InitRequest)) {
    // We compute the offset this way because filename installs can be variable length. In the
    // future, if we used this feature for files, this would allow for the same struct construction
    // on the mobile side
    uint32_t extra_info_offset = s_pb_state.receiver.length - sizeof(InitRequestExtraInfo);
    InitRequestExtraInfo *info =
        (InitRequestExtraInfo *)&s_pb_state.receiver.buffer[extra_info_offset];
    const uint32_t append_offset_magic = 0xBE4354EF;
    if (pbl_be32_to_cpu(info->init_req_magic) == append_offset_magic) {
      append_offset = pbl_be32_to_cpu(info->append_offset);
      PBL_LOG_INFO("Restarting FW Update at offset %" PRIu32, append_offset);
    }
  }

  // Setup our state
  const uint32_t size = pbl_be32_to_cpu(request->total_size);
  s_pb_state.total_size = size;
  s_pb_state.append_offset = append_offset;
  s_pb_state.remaining_bytes = size;
  s_pb_state.type = request->type;
  s_pb_state.has_cookie = request->has_cookie;
  s_pb_state.index = index;
  s_pb_state.current_command = PutBytesInit;
  s_pb_state.is_success = false;

  // Generate a token
  const uint32_t r = rand();
  s_pb_state.token = PBL_MAX(1, r);

  PBL_LOG_DBG("PutBytes Init CB. Type: %d, Idx: %" PRIu32 ", Size: %" PRIu32 " Tok: %" PRIu32,
              (int)s_pb_state.type, s_pb_state.index, s_pb_state.total_size, s_pb_state.token);

  success = prv_setup_storage_for_init_request(request, index);

  s_pb_state.start_ticks = pbl_uptime_ticks();

  if (!success) {
    PBL_LOG_WRN("Failed to init storage");
    goto exit;
  }

  prv_report(&(struct put_bytes_report){
    .type = PUT_BYTES_REPORT_START,
    .object_type = s_pb_state.type,
    .has_cookie = s_pb_state.has_cookie,
    .progress_percent = 0,
    .total_size = s_pb_state.total_size,
    .failed = false
  });

  prv_start_timer(PUT_TIMEOUT_MS, false);

exit:
  prv_mark_pb_jobs_complete(1);
  prv_send_response(success ? ResponseAck : ResponseNack, success ? s_pb_state.token : 0);

  if (!success) {
    prv_cleanup();
  }
}

static bool prv_check_putrequest_for_errors(const PutRequest *request_hdr,
                                            uint32_t tot_request_size);

static bool prv_do_put(const PutRequest *request, uint32_t request_size, uint32_t token) {
  uint32_t data_length = pbl_be32_to_cpu(request->length);

  pbl_sem_take(&s_pb_semaphore, PBL_FOREVER);
  uint32_t remaining_bytes = s_pb_state.remaining_bytes;
  pbl_sem_give(&s_pb_semaphore);

  if (prv_check_putrequest_for_errors(request, request_size) || (data_length > remaining_bytes)) {
    prv_fail(token);
    return false;
  }

  PBL_LOG_DBG("PutBytes put CB. type: %" PRIu32 ", length: %" PRIu32, (uint32_t)s_pb_state.type,
              data_length);

  int ret = pb_storage_append(&s_pb_state.storage, request->data, data_length);
  if (ret < 0) {
    PBL_LOG_ERR("Could not write the object data (%d)", ret);
    prv_fail(token);
    return false;
  }

  pbl_sem_take(&s_pb_semaphore, PBL_FOREVER);
  s_pb_state.remaining_bytes -= data_length;
  pbl_sem_give(&s_pb_semaphore);

  return true;
}

static void prv_do_commit(void) {
  uint32_t elapsed_time_ms = pbl_ticks_to_ms(pbl_uptime_ticks() - s_pb_state.start_ticks);

  const CommitRequest *request = (const CommitRequest *)s_pb_state.receiver.buffer;

  uint32_t crc = pbl_be32_to_cpu(request->crc);
  uint32_t calculated_crc = 0U;
  int ret = pb_storage_calculate_crc(&s_pb_state.storage, PutBytesCrcType_Legacy, &calculated_crc);
  bool commit_succeeded = (ret == 0) && (calculated_crc == crc);

  if (elapsed_time_ms > 0) {
    int bytes_per_sec = (int)((s_pb_state.total_size * 1000) / elapsed_time_ms);
    PBL_LOG_DBG("PutBytes pushed %d bytes/sec", bytes_per_sec);
  }

  if (commit_succeeded) {
    PBL_LOG_DBG("PutBytes commit CB. CRC matches! Calculated CRC is 0x%" PRIx32
                " expected 0x%" PRIx32,
                calculated_crc, crc);
    commit_succeeded = prv_commit_object(crc);
    s_pb_state.is_success = commit_succeeded;
  } else if (ret != 0) {
    PBL_LOG_ERR("PutBytes commit CB. CRC failed: %d", ret);
  } else {
    PBL_LOG_ERR("PutBytes commit CB. Calculated CRC is 0x%" PRIx32 " expected 0x%" PRIx32,
                calculated_crc, crc);
  }

  s_pb_state.is_success &= commit_succeeded;
  prv_mark_pb_jobs_complete(1);
  prv_cleanup_and_send_response((commit_succeeded) ? ResponseAck : ResponseNack);
}

static bool prv_is_valid_command_for_current_state(PutBytesCommand command) {
  switch (s_pb_state.current_command) {
    case PutBytesIdle:
      return (command == PutBytesInit || command == PutBytesInstall);
    case PutBytesInit:
      return (command == PutBytesPut || command == PutBytesAbort);
    case PutBytesPut:
      return (command == PutBytesPut || command == PutBytesCommit || command == PutBytesAbort);
    case PutBytesCommit:
    case PutBytesAbort:
    case PutBytesInstall:
    default:
      return false;
  }
}

static bool prv_is_invalid_command_for_current_state(PutBytesCommand command) {
  if (!prv_is_valid_command_for_current_state(command)) {
    PBL_LOG_ERR("PutBytes command 0x%x not permitted in current state 0x%x", command,
                s_pb_state.current_command);
    return true;
  }
  return false;
}

static uint32_t prv_parse_token(const PutBytesCommand command, const SharedHeader *header) {
  if (command == PutBytesInit) {
    return 0;
  }
  return pbl_be32_to_cpu(header->token);
}

static bool prv_check_for_state_error(PutBytesCommand cmd, uint32_t token, uint32_t req_length) {
  const bool has_error =
      (prv_is_invalid_command_for_current_state(cmd) ||
       prv_has_invalid_request_length(cmd, req_length) || prv_has_invalid_token(cmd, token) ||
       prv_has_invalid_fw_update_state(cmd));

  return has_error;
}

static bool prv_check_putrequest_for_errors(const PutRequest *request_hdr,
                                            uint32_t tot_request_size) {
  uint32_t req_size = tot_request_size - sizeof(PutRequest);
  uint32_t data_length = pbl_be32_to_cpu(request_hdr->length);
  if (data_length > req_size) {
    PBL_LOG_ERR("Length value longer than buffer");
    return true;
  }

  uint32_t request_token = prv_parse_token(PutBytesPut, &request_hdr->header);
  if (prv_check_for_state_error(PutBytesPut, request_token, tot_request_size)) {
    return true;
  }

  return false;
}

static void prv_process_put_requests_sys_work_cb(void *unused) {
  PutBytesPendingJobs *put_jobs = &s_pb_state.pb_pending_jobs;
  prv_lock_pb_job_state();
  put_jobs->process_scheduled = false;
  uint8_t num_put_jobs = put_jobs->num_ops_pending;
  uint8_t read_idx = put_jobs->read_idx;
  uint32_t initial_remaining_bytes = s_pb_state.remaining_bytes;
  prv_unlock_pb_job_state();

  if (num_put_jobs == 0) {
    if (s_pb_state.current_command == PutBytesIdle) {
      // We terminated the PB transfer before we were able to process the PutRequest
      prv_send_response(ResponseNack, s_pb_state.token);
    }
    return;
  }

  uint32_t token = 0;
  for (int job_idx = 0; job_idx < num_put_jobs; job_idx++) {
    PutBytesJob *job = &put_jobs->job[(read_idx + job_idx) % put_jobs->num_allocated_pb_jobs];

    // Process requests until we run into a different command
    const PutBytesCommand cmd = job->buffer[0];
    if (cmd != PutBytesPut) {
      num_put_jobs = job_idx;
      break;
    }

    token = prv_parse_token(PutBytesPut, (SharedHeader *)job->buffer);

    if (!prv_do_put((PutRequest *)job->buffer, job->request_length, token)) {
      // consume the jobs, they are all going to fail
      prv_mark_pb_jobs_complete(num_put_jobs);
      return;
    }
  }

  pbl_sem_take(&s_pb_semaphore, PBL_FOREVER);
  {
    s_pb_state.current_command = PutBytesPut;
    uint32_t bytes_transferred = initial_remaining_bytes - s_pb_state.remaining_bytes;

    prv_report(&(struct put_bytes_report){
      .type = PUT_BYTES_REPORT_PROGRESS,
      .object_type = s_pb_state.type,
      .has_cookie = s_pb_state.has_cookie,
      .progress_percent = prv_get_progress_percent(),
      .bytes_transferred = bytes_transferred,
      .failed = false,
    });
  }
  pbl_sem_give(&s_pb_semaphore);

  // (re)start timer for next event
  prv_start_timer(PUT_TIMEOUT_MS, false);

  prv_mark_pb_jobs_complete(num_put_jobs);

  // At this point we have updated the outstanding jobs. Check to see if a job started to arrive in
  // the meantime which needs to be ack'ed now that space is free
  bool do_ack;
  prv_lock_pb_job_state();
  {
    do_ack = put_jobs->need_to_ack_later;
    put_jobs->need_to_ack_later = false;
  }
  prv_unlock_pb_job_state();

  if (do_ack) { // If we did not pre-ack, we need to ack the packet now!
    prv_send_response(ResponseAck, token);
  }
}

//! One callback processes every pending PutRequest, so only queue one at a time: a callback per
//! request piles up on the background work queue while the sender keeps pace with the flash writes.
static void prv_schedule_put_requests_processing(void) {
  PutBytesPendingJobs *put_jobs = &s_pb_state.pb_pending_jobs;
  bool schedule;
  prv_lock_pb_job_state();
  {
    schedule = !put_jobs->process_scheduled;
    put_jobs->process_scheduled = true;
  }
  prv_unlock_pb_job_state();

  if (schedule && !pbl_sys_work_call(prv_process_put_requests_sys_work_cb, nullptr)) {
    prv_lock_pb_job_state();
    put_jobs->process_scheduled = false;
    prv_unlock_pb_job_state();
  }
}

static void prv_process_msg_sys_work_callback(void *unused) {
  pbl_sem_take(&s_pb_semaphore, PBL_FOREVER);

  if (!s_pb_state.receiver.buffer || s_pb_state.receiver.length == 0) {
    PBL_LOG_WRN("No message pending, PutBytes cancelled in the mean time?");
    prv_send_response(ResponseNack, s_pb_state.token);
    goto finally;
  }

  const PutBytesCommand cmd = s_pb_state.receiver.buffer[0];

  // Validation:
  const uint32_t request_token =
      prv_parse_token(cmd, (const SharedHeader *)s_pb_state.receiver.buffer);
  const bool has_error = prv_check_for_state_error(cmd, request_token, s_pb_state.receiver.length);

  if (has_error) {
    prv_fail(request_token);
    goto finally;
  }

  s_pb_state.current_command = cmd;

  switch (cmd) {
    case PutBytesInit:
      prv_do_init();
      break;
    case PutBytesPut:
      pbl_panic(); // Put Requests have their own handler
      break;
    case PutBytesCommit:
      prv_do_commit();
      break;
    case PutBytesAbort:
      prv_do_abort();
      break;
    case PutBytesInstall:
      prv_do_install(request_token);
      break;
    default:
      // This case is unreachable due to the prv_is_invalid_command_for_current_state() test.
      break;
  }

finally:
  pbl_mutex_lock(&s_receiver_lock, PBL_FOREVER);
  prv_receiver_reset();
  pbl_mutex_unlock(&s_receiver_lock);
  pbl_sem_give(&s_pb_semaphore);
}

void put_bytes_init(void) {
}

void put_bytes_cancel(void) {
  PBL_ASSERT_TASK(PebbleTask_SysWorkq);

  if ((pbl_sem_take(&s_pb_semaphore, PBL_FOREVER) != 0)) {
    PBL_LOG_ERR("Failed to acquire the put-bytes semaphore");
    return;
  }

  if (s_pb_state.current_command == PutBytesIdle) {
    PBL_LOG_DBG("Attempted to cancel put_bytes while idle, %d", s_pb_state.current_command);
  } else if (s_pb_state.type == ObjectWatchApp || s_pb_state.type == ObjectAppResources ||
             s_pb_state.type == ObjectWatchWorker) {
    PBL_LOG_DBG("Forcefully cancelling put_bytes transfer of app binaries");
    prv_cleanup();
  } else {
    PBL_LOG_DBG("Attempted to cancel put_bytes with a non desired type, %d", s_pb_state.type);
  }

  pbl_sem_give(&s_pb_semaphore);
}

// Only used by unit test
void put_bytes_deinit(void) {
  pbl_sem_deinit(&s_pb_semaphore);

  pbl_delayed_work_cancel(&s_timer);
  pb_storage_deinit(&s_pb_state.storage, false);
  prv_deinit_put_job_queue();

  s_pb_state = (PutBytesState){};
  memset(&s_ready_to_install, 0, sizeof(s_ready_to_install));
  s_fw_install_pending = false;
}

static void prv_expect_init_timeout(void) {
  pbl_sem_take(&s_pb_semaphore, PBL_FOREVER);

  pbl_delayed_work_cancel(&s_timer);

  prv_report(&(struct put_bytes_report){
    .type = PUT_BYTES_REPORT_INIT_TIMEOUT,
    .object_type = ObjectUnknown,
    .has_cookie = false,
    .progress_percent = 0,
    .total_size = 0,
    .failed = true,
  });

  pbl_sem_give(&s_pb_semaphore);
}

static void prv_timer_work(struct pbl_work *work) {
  if (s_timer_expects_init) {
    prv_expect_init_timeout();
  } else {
    prv_transfer_timeout();
  }
}

void put_bytes_expect_init(uint32_t timeout_ms) {
  pbl_sem_take(&s_pb_semaphore, PBL_FOREVER);

  if (s_pb_state.current_command != PutBytesIdle) {
    PBL_LOG_ERR("Called put_bytes_expect while put_bytes is not idle");
    pbl_sem_give(&s_pb_semaphore);
    return;
  }

  // Just in case this is called more than once
  prv_start_timer(timeout_ms, true);
  pbl_sem_give(&s_pb_semaphore);
}

void put_bytes_handle_comm_session_event(const PebbleCommSessionEvent *comm_session_event) {
  if (comm_session_event->is_system && !comm_session_event->is_open) {
    prv_cleanup_async();
  }
}

////////////////////////////////////////////////////////////////////////////////////////////////////
// Pebble protocol receiver

static bool prv_receiver_contains_put_request(void) {
  return (s_pb_state.receiver.buffer[0] == PutBytesPut);
}

static bool prv_is_message_pending_processing(void) {
  return (s_pb_state.receiver.length != 0);
}

static void prv_receiver_reset(void) {
  s_pb_state.receiver.length = 0;
  s_pb_state.receiver.buffer = nullptr;
}

static bool prv_prepare(size_t total_payload_length) {
  if (total_payload_length > PUT_BYTES_PP_BUFFER_SIZE) {
    PBL_LOG_ERR("Put Bytes message too big");
    return false;
  }

  if (!s_pb_state.receiver.buffer) {
    if (!prv_init_put_job_queue_if_necessary()) {
      return false; // OOM
    }
    s_pb_state.receiver.buffer = prv_get_next_pb_job_buffer();
    s_pb_state.receiver.length = 0;
  }

  if (prv_is_message_pending_processing()) {
    return false;
  }

  s_pb_state.receiver.length = total_payload_length;
  s_pb_state.receiver.pos = 0;
  s_pb_state.receiver.should_nack = false;

  return (s_pb_state.receiver.buffer != nullptr);
}

struct pbl_pp_receiver *prv_receiver_prepare(struct pbl_pp_session *session,
                                             const struct pbl_pp_endpoint *endpoint,
                                             size_t total_payload_length) {
  // This receiver should only be used for the Put Bytes endpoint (which has a NULL handler,
  // because this receiver calls the internal, static functions in this file directly).
  // It should only be used with the System session, we use pbl_pp_session_get_system()
  // directly, instead of passing around the session as a variable.
  PBL_ASSERTN(endpoint->handler == nullptr);

  pbl_mutex_lock(&s_receiver_lock, PBL_FOREVER);
  const bool success = prv_prepare(total_payload_length);
  pbl_mutex_unlock(&s_receiver_lock);

  if (!success) {
    prv_add_nack_no_token_system_callback();
    return nullptr;
  }

  // This is just symbolic, It just has to be non-NULL, really.
  // Since there is just once instance, we statically refer to it everywhere.
  return (struct pbl_pp_receiver *)&s_pb_state.receiver;
}

static void prv_validate_and_preack_request_if_needed(const uint8_t *rcvd_data, uint8_t length) {
  if (prv_receiver_contains_put_request()) { // beginning of a PutRequest msg?
    PutRequest *request = (PutRequest *)rcvd_data;
    uint32_t tot_payload_size = s_pb_state.receiver.length;

    // We only need the PutRequest Header to do some sanity checking so perform the check
    // now so we don't pre-ACK malformed packets
    if ((tot_payload_size < sizeof(PutRequest)) ||
        ((length >= sizeof(PutRequest)) &&
         prv_check_putrequest_for_errors(request, tot_payload_size))) {
      s_pb_state.receiver.should_nack = true;
    }

    if (!s_pb_state.receiver.should_nack) {
      prv_pre_ack_if_space_in_put_job_queue();
    }
  }
}

void prv_receiver_write(struct pbl_pp_receiver *receiver, const uint8_t *data, size_t length) {
  pbl_mutex_lock(&s_receiver_lock, PBL_FOREVER);
  if (!prv_is_message_pending_processing()) {
    // Could happen if put_bytes_cancel() was called after "prepare"
    PBL_LOG_WRN("No message pending, PutBytes cancelled? Will NACK.");
    s_pb_state.receiver.should_nack = true;
    goto finally;
  }
  PBL_ASSERTN(s_pb_state.receiver.buffer &&
              s_pb_state.receiver.pos + length <= PUT_BYTES_PP_BUFFER_SIZE);

  memcpy(s_pb_state.receiver.buffer + s_pb_state.receiver.pos, data, length);

  if (s_pb_state.receiver.pos == 0) {
    prv_validate_and_preack_request_if_needed(data, length);
  }

  s_pb_state.receiver.pos += length;

finally:
  pbl_mutex_unlock(&s_receiver_lock);
}

void prv_receiver_cleanup(struct pbl_pp_receiver *receiver) {
  // Got disconnected while in the middle of receiving a message, clean up:
  prv_cleanup_async();

  // No point in trying to Nack, because we got disconnected...
}

void prv_receiver_finish(struct pbl_pp_receiver *receiver) {
  pbl_mutex_lock(&s_receiver_lock, PBL_FOREVER);

  // A cleanup since the last write tears down the receiver and the job queue
  if (s_pb_state.receiver.should_nack || !prv_is_message_pending_processing()) {
    prv_receiver_reset();
    pbl_mutex_unlock(&s_receiver_lock);
    PBL_LOG_WRN("NACK'ing from ..._finish");
    prv_add_nack_no_token_system_callback();
    return;
  }

  prv_finalize_pb_job();
  const bool is_put = prv_receiver_contains_put_request();
  if (is_put) {
    // The PutRequest handler has no reliance on the receiver struct so mark processing as done
    prv_receiver_reset();
  }
  // Don't clean up, the receiver.buffer will be re-used for the entire Put Bytes session.
  // The Put Bytes code will clean it up itself.
  pbl_mutex_unlock(&s_receiver_lock);

  // We are still processing PB data, keep the BT connection fast
  put_bytes_set_response_time(PBL_BT_RESPONSE_TIME_MIN, PUT_BYTES_FAST_LINK_TIMEOUT_S);

  if (is_put) {
    prv_schedule_put_requests_processing();
  } else {
    pbl_sys_work_call(prv_process_msg_sys_work_callback, nullptr);
  }
}

const struct pbl_pp_receiver_api g_put_bytes_receiver_impl = {
  .prepare = prv_receiver_prepare,
  .write = prv_receiver_write,
  .finish = prv_receiver_finish,
  .cleanup = prv_receiver_cleanup,
};

PBL_PP_ENDPOINT_DEFINE_RECEIVER(PBL_PP_ENDPOINT_PUT_BYTES, g_put_bytes_receiver_impl);

////////////////////////////////////////////////////////////////////////////////////////////////////
// For Unit Testing

struct pbl_sem *put_bytes_get_semaphore(void) {
  return &s_pb_semaphore;
}

struct pbl_delayed_work *put_bytes_get_timer(void) {
  return &s_timer;
}

uint32_t put_bytes_get_index(void) {
  return s_pb_state.index;
}

#ifdef UNITTEST
PBL_T_STATIC uint8_t prv_put_bytes_get_max_batched_pb_ops(void) {
  return MAX_BATCHED_PB_PUT_OPS;
}
#endif
