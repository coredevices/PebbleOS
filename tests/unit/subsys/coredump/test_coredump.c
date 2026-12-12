/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include <pbl/coredump/arch.h>
#include <pbl/coredump/backend.h>
#include <pbl/coredump/coredump.h>
#include <pbl/coredump/format.h>
#include <pbl/drivers/flash.h>
#include <pbl/kernel/debug.h>

#include <coredump/coredump_priv.h>
#include <fake_spi_flash.h>
#include <pbl_test.h>

#define DAY_S     (24 * 60 * 60)
#define OUT_SIZE  8192
#define REGION_SZ 64

static jmp_buf s_reset;
static int s_reset_count;
static uint32_t s_time;
static bool s_in_exception;
static int s_prepare_calls;
static int s_late_prepare_calls;

static const uint8_t s_early[REGION_SZ] = {[0] = 0x11, [REGION_SZ - 1] = 0x22};
static const uint8_t s_late[REGION_SZ] = {[0] = 0x33, [REGION_SZ - 1] = 0x44};

static void prv_late_prepare(void) {
  s_late_prepare_calls++;
}

PBL_COREDUMP_REGION_DEFINE(early, s_early, sizeof(s_early));
PBL_COREDUMP_LATE_REGION_DEFINE(late, s_late, sizeof(s_late), prv_late_prepare);

// Kernel, arch and platform
//////////////////////////////////////////////////////////

char *itoa(int value, char *str, int base) {
  snprintf(str, 12, base == 16 ? "%x" : "%d", value);
  return str;
}

void kernel_pbl_log_from_fault_handler(const char *src_filename, uint16_t src_line_number,
                                       const char *message) {
}

time_t pbl_realtime(void) {
  return s_time;
}

[[noreturn]] void pbl_reboot_emergency(void) {
  s_reset_count++;
  longjmp(s_reset, 1);
}

int pbl_flash_coredump_init(const struct pbl_flash *flash) {
  return 0;
}

void pbl_coredump_platform_prepare(struct pbl_coredump_metadata *metadata) {
  s_prepare_calls++;
  strcpy(metadata->serial_number, "SERIAL");
  strcpy(metadata->build_id, "BUILD");
}

void pbl_thread_foreach(pbl_thread_info_fn fn, void *ctx) {
  struct pbl_thread_info running = {.name = "running", .id = 100, .current = true};
  struct pbl_thread_info waiting = {.name = "waiting", .id = 200};

  fn(&running, ctx);
  fn(&waiting, ctx);
}

void arch_coredump_trigger(void) {
  pbl_coredump_arch_handler();
}

void arch_coredump_thread_regs(uint32_t regs[PBL_COREDUMP_NUM_REGISTERS]) {
  for (int i = 0; i < PBL_COREDUMP_NUM_REGISTERS; i++) {
    regs[i] = 1000 + i;
  }
}

void arch_coredump_saved_regs(const struct pbl_thread *t,
                              uint32_t regs[PBL_COREDUMP_NUM_REGISTERS]) {
  for (int i = 0; i < PBL_COREDUMP_NUM_REGISTERS; i++) {
    regs[i] = 2000 + i;
  }
}

bool arch_coredump_exception_regs(uint32_t regs[PBL_COREDUMP_NUM_REGISTERS]) {
  for (int i = 0; i < PBL_COREDUMP_NUM_REGISTERS; i++) {
    regs[i] = 3000 + i;
  }
  return s_in_exception;
}

const struct pbl_coredump_extra_regs *arch_coredump_extra_regs(void) {
  static const struct pbl_coredump_extra_regs regs = {.msp = 0x1234, .psp = 0x5678};
  return &regs;
}

// A second backend, that only outputs
//////////////////////////////////////////////////////////

static uint8_t s_out[OUT_SIZE];
static size_t s_out_len;
static int s_out_start_ret;
static int s_out_write_ret;
static size_t s_out_space;
static int s_out_end_calls;
static int s_out_init_ret;
static int s_out_start_calls;
static int s_prepare_calls_at_init;
static int s_prepare_calls_at_start;

static int prv_out_init(const struct pbl_coredump_backend *backend) {
  s_prepare_calls_at_init = s_prepare_calls;
  return s_out_init_ret;
}

static int prv_out_start(const struct pbl_coredump_backend *backend, bool forced,
                         uint32_t timestamp) {
  s_out_start_calls++;
  s_prepare_calls_at_start = s_prepare_calls;
  return s_out_start_ret;
}

static int prv_out_write(const struct pbl_coredump_backend *backend, const void *data, size_t len) {
  if (s_out_write_ret < 0) {
    return s_out_write_ret;
  }
  pbl_test_assert(s_out_len + len <= OUT_SIZE);
  memcpy(&s_out[s_out_len], data, len);
  s_out_len += len;
  return 0;
}

static size_t prv_out_space(const struct pbl_coredump_backend *backend) {
  return s_out_space - s_out_len;
}

static void prv_out_end(const struct pbl_coredump_backend *backend) {
  s_out_end_calls++;
}

static const struct pbl_coredump_backend_api s_out_api = {
  .init = prv_out_init,
  .start = prv_out_start,
  .write = prv_out_write,
  .space = prv_out_space,
  .end = prv_out_end,
};

PBL_COREDUMP_BACKEND_DEFINE(out, s_out_api);

// Helpers
//////////////////////////////////////////////////////////

static void prv_dump(bool forced) {
  pbl_coredump__test_reset();
  if (setjmp(s_reset) == 0) {
    pbl_coredump_trigger(forced);
    pbl_test_fail("a dump must reset");
  }
}

static int prv_stored_time(bool unread_only, uint32_t *time_stamp) {
  struct pbl_coredump_stored stored;
  struct pbl_coredump_image_hdr hdr;

  int ret = pbl_coredump_stored_find(unread_only, &stored);
  if (ret != 0) {
    return ret;
  }
  pbl_test_assert_eq(pbl_coredump_stored_read(&stored, 0, &hdr, sizeof(hdr)), 0);
  *time_stamp = hdr.time_stamp;
  return 0;
}

static void prv_mark_read(void) {
  struct pbl_coredump_stored stored;

  pbl_test_assert_eq(pbl_coredump_stored_find(false, &stored), 0);
  pbl_test_assert_eq(pbl_coredump_stored_mark_read(&stored), 0);
}

static void prv_check_image(const uint8_t *image, size_t len, bool has_exception) {
  const struct pbl_coredump_image_hdr *hdr = (const void *)image;
  size_t offset = sizeof(*hdr);
  int threads = 0;
  int extra = 0;
  bool early = false;
  bool late = false;

  pbl_test_assert_eq(hdr->magic, PBL_COREDUMP_MAGIC);
  pbl_test_assert_eq(hdr->version, PBL_COREDUMP_VERSION);
  pbl_test_assert_eq(hdr->time_stamp, s_time);
  pbl_test_assert_str_eq((const char *)hdr->serial_number, "SERIAL");
  pbl_test_assert_str_eq((const char *)hdr->build_id, "BUILD");

  while (true) {
    const struct pbl_coredump_chunk_hdr *chunk = (const void *)&image[offset];

    offset += sizeof(*chunk);
    pbl_test_assert(offset <= len);
    if (chunk->key == PBL_COREDUMP_CHUNK_TERMINATOR) {
      break;
    }

    const uint8_t *payload = &image[offset];

    if (chunk->key == PBL_COREDUMP_CHUNK_MEMORY) {
      const struct pbl_coredump_memory_hdr *memory = (const void *)payload;
      const bool is_early = memory->start == (uint32_t)(uintptr_t)s_early;

      pbl_test_assert_eq(chunk->size, sizeof(*memory) + REGION_SZ);
      pbl_test_assert_mem_eq(payload + sizeof(*memory), is_early ? s_early : s_late, REGION_SZ);
      if (is_early) {
        early = true;
        pbl_test_assert_eq(threads, 0);
      } else {
        late = true;
        pbl_test_assert(threads > 0);
      }
    } else if (chunk->key == PBL_COREDUMP_CHUNK_EXTRA_REG) {
      const struct pbl_coredump_extra_regs *regs = (const void *)payload;

      pbl_test_assert_eq(regs->msp, 0x1234);
      pbl_test_assert_eq(regs->psp, 0x5678);
      extra++;
    } else {
      const struct pbl_coredump_thread *thread = (const void *)payload;

      pbl_test_assert_eq(chunk->key, PBL_COREDUMP_CHUNK_THREAD);
      if (threads == 0) {
        pbl_test_assert_str_eq((const char *)thread->name, "running");
        pbl_test_assert_eq(thread->running, 1);
        pbl_test_assert_eq(thread->registers[3], 1003);
      } else if (threads == 1) {
        pbl_test_assert_str_eq((const char *)thread->name, "waiting");
        pbl_test_assert_eq(thread->running, 0);
        pbl_test_assert_eq(thread->registers[3], 2003);
      } else {
        pbl_test_assert_str_eq((const char *)thread->name, "ISR");
        pbl_test_assert_eq(thread->id, 1);
        pbl_test_assert_eq(thread->registers[3], 3003);
      }
      threads++;
    }
    offset += chunk->size;
  }

  pbl_test_assert(early);
  pbl_test_assert(late);
  pbl_test_assert_eq(extra, 1);
  pbl_test_assert_eq(threads, has_exception ? 3 : 2);
  pbl_test_assert_eq(offset, len);
}

// Tests
//////////////////////////////////////////////////////////

PBL_TEST_SETUP(coredump) {
  fake_spi_flash_init(0, 32U * 1024U * 1024U);
  pbl_coredump__test_reset();
  s_reset_count = 0;
  s_time = 10 * DAY_S;
  s_in_exception = false;
  s_prepare_calls = 0;
  s_late_prepare_calls = 0;
  s_out_len = 0;
  s_out_start_ret = 0;
  s_out_write_ret = 0;
  s_out_space = OUT_SIZE;
  s_out_end_calls = 0;
  s_out_init_ret = 0;
  s_out_start_calls = 0;
  s_prepare_calls_at_init = -1;
  s_prepare_calls_at_start = -1;
}

PBL_TEST_TEARDOWN(coredump) {
  fake_spi_flash_cleanup();
}

PBL_TEST(coredump, no_dump_stored_at_first) {
  struct pbl_coredump_stored stored;

  pbl_test_assert_eq(pbl_coredump_stored_find(false, &stored), -ENOENT);
}

PBL_TEST(coredump, every_backend_gets_the_same_image) {
  struct pbl_coredump_stored stored;
  uint32_t size;
  uint8_t image[OUT_SIZE];

  prv_dump(false);

  pbl_test_assert_eq(s_prepare_calls, 1);
  pbl_test_assert_eq(s_late_prepare_calls, 1);
  pbl_test_assert_eq(s_out_end_calls, 1);
  pbl_test_assert_eq(s_reset_count, 1);
  prv_check_image(s_out, s_out_len, false);

  pbl_test_assert_eq(pbl_coredump_stored_find(true, &stored), 0);
  pbl_test_assert_eq(pbl_coredump_stored_size(&stored, &size), 0);
  pbl_test_assert_eq(size, s_out_len);
  pbl_test_assert_eq(pbl_coredump_stored_read(&stored, 0, image, size), 0);
  pbl_test_assert_mem_eq(image, s_out, size);
}

// The platform can use the drivers of the backends, and clean up before stored data is touched.
PBL_TEST(coredump, platform_prepares_between_init_and_start) {
  prv_dump(false);

  pbl_test_assert_eq(s_prepare_calls_at_init, 0);
  pbl_test_assert_eq(s_prepare_calls_at_start, 1);
}

PBL_TEST(coredump, backend_that_does_not_init_is_skipped) {
  uint32_t time_stamp;

  s_out_init_ret = -EIO;

  prv_dump(false);

  pbl_test_assert_eq(s_out_start_calls, 0);
  pbl_test_assert_eq(s_out_len, 0);
  pbl_test_assert_eq(prv_stored_time(true, &time_stamp), 0);
}

PBL_TEST(coredump, exception_adds_a_thread) {
  s_in_exception = true;

  prv_dump(false);

  prv_check_image(s_out, s_out_len, true);
}

PBL_TEST(coredump, failing_backend_does_not_affect_others) {
  struct pbl_coredump_stored stored;
  uint32_t size;
  uint8_t image[OUT_SIZE];

  s_out_write_ret = -EIO;

  prv_dump(false);

  pbl_test_assert_eq(s_out_end_calls, 1);
  pbl_test_assert_eq(pbl_coredump_stored_find(true, &stored), 0);
  pbl_test_assert_eq(pbl_coredump_stored_size(&stored, &size), 0);
  pbl_test_assert_eq(pbl_coredump_stored_read(&stored, 0, image, size), 0);
  prv_check_image(image, size, false);
}

PBL_TEST(coredump, backend_that_does_not_start_is_skipped) {
  uint32_t time_stamp;

  s_out_start_ret = -EIO;

  prv_dump(false);

  pbl_test_assert_eq(s_out_len, 0);
  pbl_test_assert_eq(prv_stored_time(true, &time_stamp), 0);
}

PBL_TEST(coredump, full_backend_ends_the_image_between_chunks) {
  struct pbl_coredump_image_hdr *hdr = (void *)s_out;
  size_t offset = sizeof(*hdr);

  s_out_space = sizeof(*hdr) + 100;

  prv_dump(false);

  pbl_test_assert_eq(s_out_end_calls, 1);
  pbl_test_assert(s_out_len <= s_out_space);

  while (true) {
    const struct pbl_coredump_chunk_hdr *chunk = (const void *)&s_out[offset];

    offset += sizeof(*chunk);
    if (chunk->key == PBL_COREDUMP_CHUNK_TERMINATOR) {
      break;
    }
    offset += chunk->size;
    pbl_test_assert(offset < s_out_len);
  }
  pbl_test_assert_eq(offset, s_out_len);
}

PBL_TEST(coredump, recent_unread_dump_is_kept) {
  uint32_t first = s_time;
  uint32_t time_stamp;

  prv_dump(false);
  s_time += DAY_S - 1;
  prv_dump(false);

  pbl_test_assert_eq(prv_stored_time(false, &time_stamp), 0);
  pbl_test_assert_eq(time_stamp, first);
}

PBL_TEST(coredump, old_unread_dump_is_replaced) {
  uint32_t time_stamp;

  prv_dump(false);
  s_time += DAY_S;
  prv_dump(false);

  pbl_test_assert_eq(prv_stored_time(false, &time_stamp), 0);
  pbl_test_assert_eq(time_stamp, s_time);
}

PBL_TEST(coredump, forced_dump_replaces_a_recent_one) {
  uint32_t time_stamp;

  prv_dump(false);
  s_time += 1;
  prv_dump(true);

  pbl_test_assert_eq(prv_stored_time(false, &time_stamp), 0);
  pbl_test_assert_eq(time_stamp, s_time);
}

PBL_TEST(coredump, read_dump_is_replaced) {
  uint32_t time_stamp;

  prv_dump(false);
  prv_mark_read();
  pbl_test_assert_eq(prv_stored_time(true, &time_stamp), -ENOENT);
  pbl_test_assert_eq(prv_stored_time(false, &time_stamp), 0);

  s_time += 1;
  prv_dump(false);

  pbl_test_assert_eq(prv_stored_time(true, &time_stamp), 0);
  pbl_test_assert_eq(time_stamp, s_time);
}

static const uint8_t *s_stored_image;
static size_t s_stored_image_len;

static int prv_image_read(const struct pbl_coredump_backend *backend, uint32_t id, uint32_t offset,
                          void *buf, size_t len) {
  if (offset > s_stored_image_len || len > s_stored_image_len - offset) {
    return -EINVAL;
  }
  memcpy(buf, &s_stored_image[offset], len);
  return 0;
}

static const struct pbl_coredump_backend_api s_image_api = {.stored_read = prv_image_read};
static const struct pbl_coredump_backend s_image_backend = {.api = &s_image_api};

static int prv_image_size(const struct pbl_coredump_chunk_hdr *chunk) {
  static uint8_t image[sizeof(struct pbl_coredump_image_hdr) + sizeof(*chunk)];
  const struct pbl_coredump_stored stored = {.backend = &s_image_backend};
  uint32_t size;

  memcpy(&image[sizeof(struct pbl_coredump_image_hdr)], chunk, sizeof(*chunk));
  s_stored_image = image;
  s_stored_image_len = sizeof(image);

  int ret = pbl_coredump_stored_size(&stored, &size);
  return (ret == 0) ? (int)size : ret;
}

PBL_TEST(coredump, corrupted_dump_is_reported) {
  const struct pbl_coredump_chunk_hdr terminator = {.key = PBL_COREDUMP_CHUNK_TERMINATOR};
  const struct pbl_coredump_chunk_hdr unknown = {.key = 7};
  const struct pbl_coredump_chunk_hdr past_the_end = {.key = PBL_COREDUMP_CHUNK_THREAD, .size = 64};
  const struct pbl_coredump_chunk_hdr overflow = {
    .key = PBL_COREDUMP_CHUNK_MEMORY,
    .size = UINT32_MAX
  };

  pbl_test_assert_eq(prv_image_size(&terminator),
                     sizeof(struct pbl_coredump_image_hdr) + sizeof(terminator));
  pbl_test_assert_eq(prv_image_size(&unknown), -EBADMSG);
  pbl_test_assert_eq(prv_image_size(&past_the_end), -EBADMSG);
  pbl_test_assert_eq(prv_image_size(&overflow), -EBADMSG);
}

PBL_TEST(coredump, reentering_resets_without_a_dump) {
  prv_dump(false);

  const size_t len = s_out_len;

  if (setjmp(s_reset) == 0) {
    pbl_coredump_trigger(false);
    pbl_test_fail("re-entering must reset");
  }

  pbl_test_assert_eq(s_out_len, len);
  pbl_test_assert_eq(s_reset_count, 2);
}
