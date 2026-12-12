/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/gpu/driver.h>
#include <pbl/kernel/sem.h>
#include <pbl/kernel/types.h>

#include <pbl_test.h>

#define MAX_SEMS 4

/* Fake GPU: a started job completes when a wait would block, unless it hangs. */
static const struct pbl_gpu *s_busy;
static bool s_hang;
static int s_hw_status;
static int s_init_ret;
static int s_op_ret;
static int s_fills;
static int s_blits;
static int s_aborts;
static struct pbl_gpu_rect s_rect;
static uint32_t s_argb;
static const struct pbl_gpu_blit *s_blit;

static struct {
  const struct pbl_sem *sem;
  uint32_t count;
} s_sems[MAX_SEMS];

static uint32_t *prv_count(const struct pbl_sem *s) {
  for (int i = 0; i < MAX_SEMS; i++) {
    if (s_sems[i].sem == s) {
      return &s_sems[i].count;
    }
  }
  for (int i = 0; i < MAX_SEMS; i++) {
    if (s_sems[i].sem == nullptr) {
      s_sems[i].sem = s;
      s_sems[i].count = s->initial;
      return &s_sems[i].count;
    }
  }
  pbl_test_fail("too many semaphores");
  return nullptr;
}

void pbl_sem_init(struct pbl_sem *s, uint32_t initial, uint32_t limit) {
  s->initial = initial;
  s->limit = limit;
  *prv_count(s) = initial;
}

void pbl_sem_deinit(struct pbl_sem *s) {
  for (int i = 0; i < MAX_SEMS; i++) {
    if (s_sems[i].sem == s) {
      s_sems[i].sem = nullptr;
    }
  }
}

static void prv_hw_finish(int status) {
  const struct pbl_gpu *gpu = s_busy;

  s_busy = nullptr;
  pbl_gpu_complete(gpu, status);
}

int pbl_sem_take(struct pbl_sem *s, pbl_timeout_t timeout) {
  uint32_t *count = prv_count(s);

  while (*count == 0U) {
    if (pbl_timeout_is_no_wait(timeout)) {
      return -EBUSY;
    } else if (s_busy != nullptr && !s_hang) {
      prv_hw_finish(s_hw_status);
    } else if (!pbl_timeout_is_forever(timeout)) {
      return -EAGAIN;
    } else {
      pbl_test_fail("waiting forever");
    }
  }
  (*count)--;
  return 0;
}

void pbl_sem_give(struct pbl_sem *s) {
  uint32_t *count = prv_count(s);

  if (*count < s->limit) {
    (*count)++;
  }
}

static int prv_init(const struct pbl_gpu *gpu) {
  return s_init_ret;
}

static int prv_fill(const struct pbl_gpu *gpu, const struct pbl_gpu_buffer *dst,
                    const struct pbl_gpu_rect *rect, uint32_t argb) {
  pbl_test_assert_eq(*prv_count(&gpu->state->free), 0);
  s_fills++;
  s_rect = *rect;
  s_argb = argb;
  if (s_op_ret == 0) {
    s_busy = gpu;
  }
  return s_op_ret;
}

static int prv_blit(const struct pbl_gpu *gpu, const struct pbl_gpu_buffer *dst,
                    const struct pbl_gpu_rect *clip, const struct pbl_gpu_blit *blit) {
  pbl_test_assert_eq(*prv_count(&gpu->state->free), 0);
  s_blits++;
  s_rect = *clip;
  s_blit = blit;
  if (s_op_ret == 0) {
    s_busy = gpu;
  }
  return s_op_ret;
}

static void prv_abort(const struct pbl_gpu *gpu) {
  s_aborts++;
  if (s_busy != nullptr) {
    prv_hw_finish(-ECANCELED);
  }
}

static const struct pbl_gpu_ops s_ops = {
  .init = prv_init,
  .fill = prv_fill,
  .blit = prv_blit,
  .abort = prv_abort,
};

static const struct pbl_gpu_ops s_no_abort_ops = {
  .init = prv_init,
  .fill = prv_fill,
  .blit = prv_blit,
};

#define RGB PBL_BIT(PBL_GPU_FORMAT_RGB565) | PBL_BIT(PBL_GPU_FORMAT_ARGB8888)

/* Plain blitter: no transforms */
PBL_GPU_STATE_DEFINE(s_gpu);
static const struct pbl_gpu s_gpu = PBL_GPU_INIT(s_gpu, "gpu", nullptr, &s_ops, .dst_formats = RGB,
                                                 .src_formats = RGB | PBL_BIT(PBL_GPU_FORMAT_A8));

/* Rotates and scales, cannot be stopped */
PBL_GPU_STATE_DEFINE(s_gpu2);
static const struct pbl_gpu s_gpu2 =
    PBL_GPU_INIT(s_gpu2, "gpu2", nullptr, &s_no_abort_ops, .dst_formats = RGB, .src_formats = RGB,
                 .flags = PBL_GPU_CAP_ROTATE | PBL_GPU_CAP_SCALE);

static uint16_t s_pixels[16 * 8];
static uint8_t s_alpha[8 * 8];

static struct pbl_gpu_buffer s_dst;
static struct pbl_gpu_buffer s_src;

static int s_done_calls;
static int s_done_status;
static void *s_done_arg;

static void prv_done(int status, void *arg) {
  s_done_calls++;
  s_done_status = status;
  s_done_arg = arg;
}

static void prv_up(void) {
  pbl_test_assert_eq(pbl_device_init(&s_gpu.dev), 0);
  pbl_test_assert_eq(pbl_device_init(&s_gpu2.dev), 0);
}

static void prv_assert_free(const struct pbl_gpu *gpu) {
  pbl_test_assert_eq(*prv_count(&gpu->state->free), 1);
}

static void prv_assert_rect(int16_t x, int16_t y, uint16_t w, uint16_t h) {
  pbl_test_assert_eq(s_rect.x, x);
  pbl_test_assert_eq(s_rect.y, y);
  pbl_test_assert_eq(s_rect.width, w);
  pbl_test_assert_eq(s_rect.height, h);
}

PBL_TEST_SETUP(gpu) {
  s_gpu_device_state = (struct pbl_device_state){0};
  s_gpu2_device_state = (struct pbl_device_state){0};
  s_gpu_gpu_state = (struct pbl_gpu_state){.free = PBL_SEM_INITIALIZER(1, 1)};
  s_gpu2_gpu_state = (struct pbl_gpu_state){.free = PBL_SEM_INITIALIZER(1, 1)};
  for (int i = 0; i < MAX_SEMS; i++) {
    s_sems[i].sem = nullptr;
  }
  s_busy = nullptr;
  s_hang = false;
  s_hw_status = 0;
  s_init_ret = 0;
  s_op_ret = 0;
  s_fills = 0;
  s_blits = 0;
  s_aborts = 0;
  s_rect = (struct pbl_gpu_rect){0};
  s_argb = 0;
  s_blit = nullptr;
  s_done_calls = 0;
  s_done_status = 1;
  s_done_arg = nullptr;
  s_dst = (struct pbl_gpu_buffer){
    .data = s_pixels,
    .pitch = 32,
    .width = 16,
    .height = 8,
    .format = PBL_GPU_FORMAT_RGB565
  };
  s_src = (struct pbl_gpu_buffer){
    .data = s_alpha,
    .pitch = 8,
    .width = 8,
    .height = 8,
    .format = PBL_GPU_FORMAT_A8
  };
}

PBL_TEST(gpu, caps) {
  const struct pbl_gpu_caps *caps = pbl_gpu_get_caps(&s_gpu2);

  pbl_test_assert_eq(caps->dst_formats, RGB);
  pbl_test_assert_eq(caps->flags, PBL_GPU_CAP_ROTATE | PBL_GPU_CAP_SCALE);
}

PBL_TEST(gpu, not_ready) {
  struct pbl_gpu_blit blit = {.src = &s_src, .alpha = 255};

  pbl_test_assert_eq(pbl_gpu_fill(&s_gpu, &s_dst, nullptr, 0xff000000), -ENODEV);
  pbl_test_assert_eq(pbl_gpu_blit(&s_gpu, &s_dst, nullptr, &blit), -ENODEV);

  s_init_ret = -EIO;
  pbl_test_assert_eq(pbl_device_init(&s_gpu.dev), -EIO);
  pbl_test_assert_eq(pbl_gpu_fill_async(&s_gpu, &s_dst, nullptr, 0xff000000, prv_done, nullptr),
                     -ENODEV);
  pbl_test_assert_eq(s_fills + s_blits, 0);
  pbl_test_assert_eq(s_done_calls, 0);
}

PBL_TEST(gpu, fill) {
  prv_up();
  pbl_test_assert_eq(pbl_gpu_fill(&s_gpu, &s_dst, nullptr, 0xff123456), 0);
  pbl_test_assert_eq(s_fills, 1);
  pbl_test_assert_eq(s_argb, 0xff123456);
  prv_assert_rect(0, 0, 16, 8);
  prv_assert_free(&s_gpu);
}

PBL_TEST(gpu, fill_clips) {
  struct pbl_gpu_rect rect = {.x = -4, .y = 6, .width = 10, .height = 10};

  prv_up();
  pbl_test_assert_eq(pbl_gpu_fill(&s_gpu, &s_dst, &rect, 0x80ffffff), 0);
  prv_assert_rect(0, 6, 6, 2);
}

PBL_TEST(gpu, fill_nothing_to_draw) {
  struct pbl_gpu_rect outside = {.x = 16, .y = 0, .width = 4, .height = 4};
  struct pbl_gpu_rect above = {.x = 0, .y = -4, .width = 4, .height = 4};
  struct pbl_gpu_rect empty = {.x = 2, .y = 2, .width = 0, .height = 4};
  int arg;

  prv_up();
  pbl_test_assert_eq(pbl_gpu_fill(&s_gpu, &s_dst, &outside, 0xffffffff), 0);
  pbl_test_assert_eq(pbl_gpu_fill(&s_gpu, &s_dst, &above, 0xffffffff), 0);
  pbl_test_assert_eq(pbl_gpu_fill(&s_gpu, &s_dst, &empty, 0xffffffff), 0);
  pbl_test_assert_eq(pbl_gpu_fill(&s_gpu, &s_dst, nullptr, 0x00ffffff), 0);
  pbl_test_assert_eq(s_fills, 0);
  prv_assert_free(&s_gpu);

  /* An asynchronous job with nothing to do is done at once */
  pbl_test_assert_eq(pbl_gpu_fill_async(&s_gpu, &s_dst, &outside, 0xffffffff, prv_done, &arg), 0);
  pbl_test_assert_eq(s_done_calls, 1);
  pbl_test_assert_eq(s_done_status, 0);
  pbl_test_assert_ptr_eq(s_done_arg, &arg);
  prv_assert_free(&s_gpu);
}

PBL_TEST(gpu, fill_invalid_buffer) {
  struct pbl_gpu_buffer buf;

  prv_up();
  pbl_test_assert_eq(pbl_gpu_fill(&s_gpu, nullptr, nullptr, 0xffffffff), -EINVAL);

  buf = s_dst;
  buf.format = PBL_GPU_FORMAT_COUNT;
  pbl_test_assert_eq(pbl_gpu_fill(&s_gpu, &buf, nullptr, 0xffffffff), -EINVAL);

  buf = s_dst;
  buf.format = PBL_GPU_FORMAT_A8;
  pbl_test_assert_eq(pbl_gpu_fill(&s_gpu, &buf, nullptr, 0xffffffff), -ENOTSUP);

  buf = s_dst;
  buf.data = nullptr;
  pbl_test_assert_eq(pbl_gpu_fill(&s_gpu, &buf, nullptr, 0xffffffff), -ENOTSUP);

  buf = s_dst;
  buf.width = 0;
  pbl_test_assert_eq(pbl_gpu_fill(&s_gpu, &buf, nullptr, 0xffffffff), -ENOTSUP);

  buf = s_dst;
  buf.height = 0;
  pbl_test_assert_eq(pbl_gpu_fill(&s_gpu, &buf, nullptr, 0xffffffff), -ENOTSUP);

  buf = s_dst;
  buf.pitch = 31;
  pbl_test_assert_eq(pbl_gpu_fill(&s_gpu, &buf, nullptr, 0xffffffff), -ENOTSUP);

  buf = s_dst;
  buf.format = PBL_GPU_FORMAT_ARGB8888;
  pbl_test_assert_eq(pbl_gpu_fill(&s_gpu, &buf, nullptr, 0xffffffff), -ENOTSUP);
  buf.pitch = 64;
  buf.height = 2;
  pbl_test_assert_eq(pbl_gpu_fill(&s_gpu, &buf, nullptr, 0xffffffff), 0);

  pbl_test_assert_eq(s_fills, 1);
  prv_assert_free(&s_gpu);
}

PBL_TEST(gpu, fill_driver_error) {
  prv_up();
  s_op_ret = -EIO;
  pbl_test_assert_eq(pbl_gpu_fill(&s_gpu, &s_dst, nullptr, 0xffffffff), -EIO);
  pbl_test_assert_eq(pbl_gpu_fill_async(&s_gpu, &s_dst, nullptr, 0xffffffff, prv_done, nullptr),
                     -EIO);
  pbl_test_assert_eq(s_done_calls, 0);
  prv_assert_free(&s_gpu);
}

PBL_TEST(gpu, fill_hw_error) {
  prv_up();
  s_hw_status = -EFAULT;
  pbl_test_assert_eq(pbl_gpu_fill(&s_gpu, &s_dst, nullptr, 0xffffffff), -EFAULT);
  prv_assert_free(&s_gpu);
}

PBL_TEST(gpu, async_holds_the_gpu) {
  int arg;

  prv_up();
  pbl_test_assert_eq(pbl_gpu_fill_async(&s_gpu, &s_dst, nullptr, 0xffffffff, prv_done, &arg), 0);
  pbl_test_assert_eq(s_done_calls, 0);
  pbl_test_assert_eq(*prv_count(&s_gpu_gpu_state.free), 0);

  pbl_test_assert_eq(pbl_gpu_fill_async(&s_gpu, &s_dst, nullptr, 0xffffffff, prv_done, nullptr),
                     -EBUSY);
  pbl_test_assert_eq(s_fills, 1);

  prv_hw_finish(-EIO);
  pbl_test_assert_eq(s_done_calls, 1);
  pbl_test_assert_eq(s_done_status, -EIO);
  pbl_test_assert_ptr_eq(s_done_arg, &arg);
  prv_assert_free(&s_gpu);

  pbl_test_assert_eq(pbl_gpu_wait(&s_gpu, PBL_NO_WAIT), -EIO);
  prv_assert_free(&s_gpu);
}

PBL_TEST(gpu, wait_for_async_job) {
  prv_up();
  pbl_test_assert_eq(pbl_gpu_fill_async(&s_gpu, &s_dst, nullptr, 0xffffffff, nullptr, nullptr), 0);
  pbl_test_assert_eq(pbl_gpu_wait(&s_gpu, PBL_MSEC(100)), 0);
  prv_assert_free(&s_gpu);
}

PBL_TEST(gpu, sync_waits_for_previous_job) {
  prv_up();
  pbl_test_assert_eq(pbl_gpu_fill_async(&s_gpu, &s_dst, nullptr, 0xffffffff, prv_done, nullptr), 0);
  pbl_test_assert_eq(pbl_gpu_fill(&s_gpu, &s_dst, nullptr, 0xff000000), 0);
  pbl_test_assert_eq(s_done_calls, 1);
  pbl_test_assert_eq(s_fills, 2);
  prv_assert_free(&s_gpu);
}

PBL_TEST(gpu, wait_timeout_aborts) {
  prv_up();
  s_hang = true;
  pbl_test_assert_eq(pbl_gpu_fill_async(&s_gpu, &s_dst, nullptr, 0xffffffff, prv_done, nullptr), 0);
  pbl_test_assert_eq(pbl_gpu_wait(&s_gpu, PBL_MSEC(10)), -ETIMEDOUT);
  pbl_test_assert_eq(s_aborts, 1);
  pbl_test_assert_eq(s_done_calls, 1);
  pbl_test_assert_eq(s_done_status, -ECANCELED);
  prv_assert_free(&s_gpu);
}

PBL_TEST(gpu, wait_timeout_without_abort) {
  prv_up();
  s_hang = true;
  pbl_test_assert_eq(pbl_gpu_fill_async(&s_gpu2, &s_dst, nullptr, 0xffffffff, nullptr, nullptr), 0);
  pbl_test_assert_eq(pbl_gpu_wait(&s_gpu2, PBL_MSEC(10)), -ETIMEDOUT);
  pbl_test_assert_eq(*prv_count(&s_gpu2_gpu_state.free), 0);

  prv_hw_finish(0);
  prv_assert_free(&s_gpu2);
}

PBL_TEST(gpu, sync_timeout_aborts) {
  struct pbl_gpu_blit blit = {.src = &s_src, .alpha = 255};

  prv_up();
  s_hang = true;
  pbl_test_assert_eq(pbl_gpu_fill(&s_gpu, &s_dst, nullptr, 0xffffffff), -ETIMEDOUT);
  pbl_test_assert_eq(s_aborts, 1);
  prv_assert_free(&s_gpu);

  pbl_test_assert_eq(pbl_gpu_blit(&s_gpu, &s_dst, nullptr, &blit), -ETIMEDOUT);
  pbl_test_assert_eq(s_aborts, 2);
  prv_assert_free(&s_gpu);
}

PBL_TEST(gpu, blit) {
  struct pbl_gpu_blit blit = {.src = &s_src, .x = 2, .y = 1, .alpha = 128, .color = 0xff0000};
  struct pbl_gpu_rect clip = {.x = 4, .y = 2, .width = 100, .height = 3};

  prv_up();
  pbl_test_assert_eq(pbl_gpu_blit(&s_gpu, &s_dst, &clip, &blit), 0);
  pbl_test_assert_eq(s_blits, 1);
  pbl_test_assert_ptr_eq(s_blit, &blit);
  prv_assert_rect(4, 2, 12, 3);
  prv_assert_free(&s_gpu);
}

PBL_TEST(gpu, blit_async) {
  struct pbl_gpu_blit blit = {.src = &s_src, .alpha = 255};
  int arg;

  prv_up();
  pbl_test_assert_eq(pbl_gpu_blit_async(&s_gpu, &s_dst, nullptr, &blit, prv_done, &arg), 0);
  pbl_test_assert_eq(pbl_gpu_blit_async(&s_gpu, &s_dst, nullptr, &blit, prv_done, &arg), -EBUSY);
  prv_hw_finish(0);
  pbl_test_assert_eq(s_done_calls, 1);
  pbl_test_assert_eq(s_done_status, 0);
  prv_assert_free(&s_gpu);
}

PBL_TEST(gpu, blit_nothing_to_draw) {
  struct pbl_gpu_blit blit = {.src = &s_src, .alpha = 0};
  struct pbl_gpu_rect outside = {.x = 0, .y = 8, .width = 4, .height = 4};

  prv_up();
  pbl_test_assert_eq(pbl_gpu_blit(&s_gpu, &s_dst, nullptr, &blit), 0);
  blit.alpha = 255;
  pbl_test_assert_eq(pbl_gpu_blit(&s_gpu, &s_dst, &outside, &blit), 0);
  pbl_test_assert_eq(s_blits, 0);
  prv_assert_free(&s_gpu);
}

PBL_TEST(gpu, blit_invalid) {
  struct pbl_gpu_blit blit = {.src = nullptr, .alpha = 255};
  struct pbl_gpu_buffer src = s_src;

  prv_up();
  pbl_test_assert_eq(pbl_gpu_blit(&s_gpu, nullptr, nullptr, &blit), -EINVAL);
  pbl_test_assert_eq(pbl_gpu_blit(&s_gpu, &s_dst, nullptr, nullptr), -EINVAL);
  pbl_test_assert_eq(pbl_gpu_blit(&s_gpu, &s_dst, nullptr, &blit), -EINVAL);

  blit.src = &src;
  src.format = PBL_GPU_FORMAT_RGB888;
  pbl_test_assert_eq(pbl_gpu_blit(&s_gpu, &s_dst, nullptr, &blit), -ENOTSUP);

  src = s_src;
  pbl_test_assert_eq(pbl_gpu_blit(&s_gpu2, &s_dst, nullptr, &blit), -ENOTSUP);

  src.pitch = 7;
  pbl_test_assert_eq(pbl_gpu_blit(&s_gpu, &s_dst, nullptr, &blit), -ENOTSUP);

  src = s_src;
  s_dst.format = PBL_GPU_FORMAT_A8;
  pbl_test_assert_eq(pbl_gpu_blit(&s_gpu, &s_dst, nullptr, &blit), -ENOTSUP);

  pbl_test_assert_eq(s_blits, 0);
  prv_assert_free(&s_gpu);
}

PBL_TEST(gpu, blit_transform_needs_caps) {
  struct pbl_gpu_transform tf = {.scale_x = PBL_GPU_SCALE_NONE, .scale_y = PBL_GPU_SCALE_NONE};
  struct pbl_gpu_buffer src =
      {.data = s_pixels, .pitch = 32, .width = 16, .height = 8, .format = PBL_GPU_FORMAT_RGB565};
  struct pbl_gpu_blit blit = {.src = &src, .alpha = 255, .transform = &tf};

  prv_up();

  /* Identity, and whole turns, need nothing */
  pbl_test_assert_eq(pbl_gpu_blit(&s_gpu, &s_dst, nullptr, &blit), 0);
  tf.angle = -3600;
  pbl_test_assert_eq(pbl_gpu_blit(&s_gpu, &s_dst, nullptr, &blit), 0);

  tf.angle = 900;
  pbl_test_assert_eq(pbl_gpu_blit(&s_gpu, &s_dst, nullptr, &blit), -ENOTSUP);
  pbl_test_assert_eq(pbl_gpu_blit(&s_gpu2, &s_dst, nullptr, &blit), 0);

  tf.angle = 0;
  tf.scale_x = 512;
  pbl_test_assert_eq(pbl_gpu_blit(&s_gpu, &s_dst, nullptr, &blit), -ENOTSUP);
  pbl_test_assert_eq(pbl_gpu_blit(&s_gpu2, &s_dst, nullptr, &blit), 0);

  tf.scale_x = PBL_GPU_SCALE_NONE;
  tf.scale_y = 128;
  pbl_test_assert_eq(pbl_gpu_blit(&s_gpu, &s_dst, nullptr, &blit), -ENOTSUP);

  tf.scale_y = 0;
  pbl_test_assert_eq(pbl_gpu_blit(&s_gpu2, &s_dst, nullptr, &blit), -EINVAL);
  tf.scale_y = PBL_GPU_SCALE_NONE;
  tf.scale_x = 0;
  pbl_test_assert_eq(pbl_gpu_blit(&s_gpu2, &s_dst, nullptr, &blit), -EINVAL);

  pbl_test_assert_eq(s_blits, 4);
}

PBL_TEST(gpu, blit_driver_error) {
  struct pbl_gpu_blit blit = {.src = &s_src, .alpha = 255};

  prv_up();
  s_op_ret = -EIO;
  pbl_test_assert_eq(pbl_gpu_blit(&s_gpu, &s_dst, nullptr, &blit), -EIO);
  prv_assert_free(&s_gpu);
}
