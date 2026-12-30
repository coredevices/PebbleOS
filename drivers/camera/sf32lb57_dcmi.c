/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <string.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/camera/sf32lb57_dcmi.h>
#include <pbl/kernel/cache.h>
#include <pbl/kernel/delay.h>
#include <pbl/kernel/idle.h>
#include <pbl/kernel/mmio.h>
#include <pbl/logging/logging.h>
#include <pbl/soc/sifli/idle.h>
#include <pbl/util/bits.h>
#include <pbl/util/misc.h>

#include <hardware/sf32lb57_dcmi.h>

PBL_LOG_MODULE_DEFINE(driver_camera_sf32lb57_dcmi, CONFIG_DRIVER_CAMERA_LOG_LEVEL);

// The interface is reset with its clock gated, and left so for a while
#define RESET_DELAY_MS 2U
// Waiting for the capture logic, clocked by the sensor, to leave its reset
#define RSTB_TIMEOUT_US 100000U

#define WORD_SIZE 4U
// More words than the FIFO holds
#define FIFO_WORDS 512U
// A frame ends at a DMA request, each for a whole burst
#define FRAME_SIZE_ALIGN (CAMERA_SF32LB57_DCMI_BURST * WORD_SIZE)

#define INT_ERRORS (DCMI_INT_OVR | DCMI_INT_FSM_ERR)

static const struct pbl_camera_sf32lb57_dcmi *prv_dcmi(const struct pbl_camera *cam) {
  return PBL_CONTAINER_OF(cam, const struct pbl_camera_sf32lb57_dcmi, cam);
}

static inline uint32_t prv_getreg(const struct pbl_camera_sf32lb57_dcmi *dcmi, uint32_t offset) {
  return pbl_readl(dcmi->base + offset);
}

static inline void prv_putreg(const struct pbl_camera_sf32lb57_dcmi *dcmi, uint32_t offset,
                              uint32_t value) {
  pbl_writel(value, dcmi->base + offset);
}

static void prv_dma_done(void *arg, int status);

// Called with interrupts locked, or before the interface captures. A JPEG frame is of any size:
// its transfer is one that never completes, of the whole buffer.
static int prv_arm(const struct pbl_camera_sf32lb57_dcmi *dcmi) {
  struct pbl_camera_sf32lb57_dcmi_state *state = dcmi->state;

  state->armed = state->frame_size;
  if (state->jpeg) {
    state->armed = state->cur->size - (state->cur->size % FRAME_SIZE_ALIGN);
  }
  if (state->armed == 0U) {
    return -EINVAL;
  }

  pbl_dcache_invalidate_range(state->cur->data, state->cur->size);

  return pbl_dma_prep_slave_single(dcmi->dma, state->cur->data, state->armed, PBL_DMA_DEV_TO_MEM,
                                   prv_dma_done, (void *)dcmi);
}

// The frame boundaries are lost once a word is: the interface starts over on the same buffer
static void prv_fail(const struct pbl_camera_sf32lb57_dcmi *dcmi) {
  prv_putreg(dcmi, SF32LB57_DCMI_IE_OFFSET, 0U);
  pbl_modifyl(DCMI_CR_CAPTURE, 0U, dcmi->base + SF32LB57_DCMI_CR_OFFSET);
  (void)pbl_dma_terminate(dcmi->dma);
  (void)pbl_work_submit(&pbl_sys_workq, &dcmi->state->recover);
}

// Called with interrupts locked. The next frame starts after the vertical blanking, which leaves
// the time to arm its transfer.
static void prv_frame_done(const struct pbl_camera_sf32lb57_dcmi *dcmi, size_t len) {
  struct pbl_camera_sf32lb57_dcmi_state *state = dcmi->state;

  pbl_camera_buffer_done(&dcmi->cam, state->cur, len);

  state->cur = pbl_camera_buffer_get(&dcmi->cam);
  if (state->cur == nullptr) {
    prv_putreg(dcmi, SF32LB57_DCMI_IE_OFFSET, 0U);
    pbl_modifyl(DCMI_CR_CAPTURE, 0U, dcmi->base + SF32LB57_DCMI_CR_OFFSET);
    state->starved = true;
    return;
  }

  if (prv_arm(dcmi) != 0) {
    prv_fail(dcmi);
  }
}

static void prv_dma_done(void *arg, int status) {
  const struct pbl_camera_sf32lb57_dcmi *dcmi = arg;
  struct pbl_camera_sf32lb57_dcmi_state *state = dcmi->state;

  if (!state->started) {
    return;
  }

  // A JPEG frame that fills its buffer before it ends is lost, and the words after it too
  if (status != 0 || state->jpeg) {
    state->overflow = status == 0;
    prv_fail(dcmi);
    return;
  }

  prv_frame_done(dcmi, state->frame_size);
}

// Called with interrupts locked: a JPEG frame ended. The interface counted its bytes, and holds
// its last words, a burst at most, for the driver to read.
static void prv_jpeg_done(const struct pbl_camera_sf32lb57_dcmi *dcmi) {
  struct pbl_camera_sf32lb57_dcmi_state *state = dcmi->state;
  size_t count = prv_getreg(dcmi, SF32LB57_DCMI_JPEG_BYTE_OFFSET);
  uint8_t *data = state->cur->data;
  size_t residue = 0U;
  size_t len;

  (void)pbl_dma_terminate(dcmi->dma);
  (void)pbl_dma_tx_status(dcmi->dma, &residue);
  len = state->armed - PBL_MIN(residue, state->armed);

  if (count > len + FRAME_SIZE_ALIGN) {
    prv_fail(dcmi);
    return;
  }

  for (; len < count; len += WORD_SIZE) {
    uint32_t word = prv_getreg(dcmi, SF32LB57_DCMI_DR_OFFSET);

    if (len + WORD_SIZE <= state->cur->size) {
      memcpy(&data[len], &word, WORD_SIZE);
    }
  }

  // The words the interface pads a frame with would start the next one
  for (unsigned int i = 0U; i < FIFO_WORDS; i++) {
    if ((prv_getreg(dcmi, SF32LB57_DCMI_SR_OFFSET) & DCMI_SR_FNE) == 0U) {
      break;
    }
    (void)prv_getreg(dcmi, SF32LB57_DCMI_DR_OFFSET);
  }

  // Nothing of a frame, or one larger than its buffer: the next one takes the same buffer
  if (count == 0U || count > state->cur->size) {
    if (prv_arm(dcmi) != 0) {
      prv_fail(dcmi);
    }
    return;
  }

  prv_frame_done(dcmi, count);
}

static int prv_hw_start(const struct pbl_camera_sf32lb57_dcmi *dcmi) {
  uint32_t cr = 0U;
  int ret;

  ret = pbl_reset_reset(&dcmi->rst);
  if (ret != 0) {
    return ret;
  }

  pbl_sleep_ms(RESET_DELAY_MS);

  ret = pbl_clk_enable(&dcmi->clk);
  if (ret != 0) {
    return ret;
  }

  dcmi->state->clocked = true;

  // The polarity bits give the level of the signals while pixels are sent
  if (!dcmi->hsync_active_high) {
    cr |= DCMI_CR_HSPOL;
  }
  if (!dcmi->vsync_active_high) {
    cr |= DCMI_CR_VSPOL;
  }
  if (!dcmi->pclk_sample_rising) {
    cr |= DCMI_CR_PCKPOL;
  }
  // The frames end with the vertical synchronization, their lines being of any length
  if (dcmi->state->jpeg) {
    cr |= DCMI_CR_JPEG;
  }

  prv_putreg(dcmi, SF32LB57_DCMI_CR_OFFSET, cr);
  prv_putreg(dcmi, SF32LB57_DCMI_DMA_CR_OFFSET,
             PBL_FIELD_PREP(DCMI_DMA_CR_DMA_NUM_MASK, CAMERA_SF32LB57_DCMI_BURST));
  prv_putreg(dcmi, SF32LB57_DCMI_ISC_OFFSET, DCMI_INT_ALL);

  return 0;
}

static void prv_hw_stop(const struct pbl_camera_sf32lb57_dcmi *dcmi) {
  // A reset that failed left the interface without its clock
  if (!dcmi->state->clocked) {
    return;
  }

  prv_putreg(dcmi, SF32LB57_DCMI_IE_OFFSET, 0U);
  prv_putreg(dcmi, SF32LB57_DCMI_CR_OFFSET, 0U);
  (void)pbl_dma_terminate(dcmi->dma);
  (void)pbl_clk_disable(&dcmi->clk);
  dcmi->state->clocked = false;
}

// Capture from the next frame on into the current buffer
static int prv_capture(const struct pbl_camera_sf32lb57_dcmi *dcmi) {
  int ret;

  if (!dcmi->state->clocked) {
    return -EIO;
  }

  pbl_modifyl(0U, DCMI_CR_ENABLE | DCMI_CR_RSTB, dcmi->base + SF32LB57_DCMI_CR_OFFSET);
  ret = PBL_POLL_BUSY_US((prv_getreg(dcmi, SF32LB57_DCMI_CR_OFFSET) & DCMI_CR_RSTB_S) != 0U, 10U,
                         RSTB_TIMEOUT_US);
  if (ret != 0) {
    PBL_LOG_ERR("%s: no pixel clock", dcmi->cam.dev.name);
    return -EIO;
  }

  ret = prv_arm(dcmi);
  if (ret != 0) {
    return ret;
  }

  prv_putreg(dcmi, SF32LB57_DCMI_ISC_OFFSET, DCMI_INT_ALL);
  prv_putreg(dcmi, SF32LB57_DCMI_IE_OFFSET, INT_ERRORS | (dcmi->state->jpeg ? DCMI_INT_FRAME : 0U));
  pbl_modifyl(0U, DCMI_CR_CAPTURE, dcmi->base + SF32LB57_DCMI_CR_OFFSET);

  return 0;
}

// Take a buffer and capture into it, or wait for one
static int prv_next(const struct pbl_camera_sf32lb57_dcmi *dcmi) {
  struct pbl_camera_sf32lb57_dcmi_state *state = dcmi->state;

  state->cur = pbl_camera_buffer_get(&dcmi->cam);
  if (state->cur == nullptr) {
    state->starved = true;
    return 0;
  }

  state->starved = false;

  return prv_capture(dcmi);
}

void pbl_camera_sf32lb57_dcmi_recover(struct pbl_work *work) {
  struct pbl_camera_sf32lb57_dcmi_state *state =
      PBL_CONTAINER_OF(work, struct pbl_camera_sf32lb57_dcmi_state, recover);
  const struct pbl_camera_sf32lb57_dcmi *dcmi = state->dcmi;
  int ret;

  pbl_mutex_lock(&state->lock, PBL_FOREVER);

  if (state->started) {
    if (state->overflow) {
      PBL_LOG_DBG("%s: frame larger than its buffer", dcmi->cam.dev.name);
      state->overflow = false;
    } else {
      PBL_LOG_WRN("%s: capture error, resetting the interface", dcmi->cam.dev.name);
    }

    // Only a reset brings back an interface that lost a word
    prv_hw_stop(dcmi);
    ret = prv_hw_start(dcmi);
    // Without a buffer, the next one queued captures
    if (ret == 0 && state->cur == nullptr) {
      state->starved = true;
    } else if (ret == 0) {
      ret = prv_capture(dcmi);
    }
    if (ret != 0) {
      PBL_LOG_ERR("%s: capture not restarted (%d)", dcmi->cam.dev.name, ret);
      pbl_camera_error(&dcmi->cam, ret);
    }
  }

  pbl_mutex_unlock(&state->lock);
}

static int prv_init(const struct pbl_camera *cam) {
  const struct pbl_camera_sf32lb57_dcmi *dcmi = prv_dcmi(cam);
  const struct pbl_dma_slave_config cfg = {
    .src_addr = dcmi->base + SF32LB57_DCMI_DR_OFFSET,
    .src_addr_width = PBL_DMA_SLAVE_BUSWIDTH_4_BYTES,
    .src_maxburst = CAMERA_SF32LB57_DCMI_BURST,
  };
  int ret;

  dcmi->state->dcmi = dcmi;

  ret = pbl_dma_slave_config(dcmi->dma, &cfg);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_pinctrl_select_state(&dcmi->pinctrl, PBL_PINCTRL_STATE_DEFAULT);
  if (ret != 0) {
    return ret;
  }

  pbl_irq_enable(dcmi->irq);

  return 0;
}

static int prv_get_modes(const struct pbl_camera *cam, const struct pbl_camera_mode **modes,
                         size_t *num_modes) {
  return pbl_camera_sensor_get_modes(prv_dcmi(cam)->sensor, modes, num_modes);
}

static int prv_set_mode(const struct pbl_camera *cam, const struct pbl_camera_mode *mode) {
  struct pbl_camera_sf32lb57_dcmi_state *state = prv_dcmi(cam)->state;
  size_t frame_size = pbl_camera_frame_size(mode);
  bool jpeg = mode->format == PBL_CAMERA_FORMAT_JPEG;

  if (!jpeg && (frame_size % FRAME_SIZE_ALIGN) != 0U) {
    return -EINVAL;
  }

  state->mode = *mode;
  state->frame_size = frame_size;
  state->jpeg = jpeg;

  return 0;
}

static int prv_start(const struct pbl_camera *cam) {
  const struct pbl_camera_sf32lb57_dcmi *dcmi = prv_dcmi(cam);
  struct pbl_camera_sf32lb57_dcmi_state *state = dcmi->state;
  int ret;

  pbl_mutex_lock(&state->lock, PBL_FOREVER);
  pbl_idle_state_block(SOC_SF32LB_IDLE_DEEPSLEEP);

  ret = pbl_camera_sensor_start(dcmi->sensor, &state->mode);
  if (ret != 0) {
    goto err_idle;
  }

  ret = prv_hw_start(dcmi);
  if (ret != 0) {
    goto err_sensor;
  }

  state->started = true;
  state->overflow = false;
  ret = prv_next(dcmi);
  if (ret != 0) {
    state->started = false;
    state->cur = nullptr;
    prv_hw_stop(dcmi);
    goto err_sensor;
  }

  pbl_mutex_unlock(&state->lock);

  return 0;

err_sensor:
  (void)pbl_camera_sensor_stop(dcmi->sensor);
err_idle:
  pbl_idle_state_release(SOC_SF32LB_IDLE_DEEPSLEEP);
  pbl_mutex_unlock(&state->lock);

  return ret;
}

static int prv_stop(const struct pbl_camera *cam) {
  const struct pbl_camera_sf32lb57_dcmi *dcmi = prv_dcmi(cam);
  struct pbl_camera_sf32lb57_dcmi_state *state = dcmi->state;
  int ret;

  pbl_irq_lock();
  state->started = false;
  prv_putreg(dcmi, SF32LB57_DCMI_IE_OFFSET, 0U);
  pbl_irq_unlock();

  (void)pbl_work_cancel_sync(&state->recover);

  pbl_mutex_lock(&state->lock, PBL_FOREVER);
  prv_hw_stop(dcmi);
  state->cur = nullptr;
  ret = pbl_camera_sensor_stop(dcmi->sensor);
  pbl_idle_state_release(SOC_SF32LB_IDLE_DEEPSLEEP);
  pbl_mutex_unlock(&state->lock);

  return ret;
}

static void prv_buffer_queued(const struct pbl_camera *cam) {
  const struct pbl_camera_sf32lb57_dcmi *dcmi = prv_dcmi(cam);
  struct pbl_camera_sf32lb57_dcmi_state *state = dcmi->state;
  int ret = 0;

  pbl_mutex_lock(&state->lock, PBL_FOREVER);
  if (state->started && state->starved) {
    ret = prv_next(dcmi);
  }
  pbl_mutex_unlock(&state->lock);

  if (ret != 0) {
    PBL_LOG_ERR("%s: capture not restarted (%d)", cam->dev.name, ret);
    pbl_camera_error(cam, ret);
  }
}

void pbl_camera_sf32lb57_dcmi_irq_handler(const struct pbl_camera_sf32lb57_dcmi *dcmi) {
  uint32_t pending = prv_getreg(dcmi, SF32LB57_DCMI_MIS_OFFSET);

  prv_putreg(dcmi, SF32LB57_DCMI_ISC_OFFSET, pending);

  if (!dcmi->state->started) {
    return;
  }

  if ((pending & INT_ERRORS) != 0U) {
    prv_fail(dcmi);
    return;
  }

  if ((pending & DCMI_INT_FRAME) != 0U) {
    pbl_irq_lock();
    if (dcmi->state->cur != nullptr &&
        (prv_getreg(dcmi, SF32LB57_DCMI_IE_OFFSET) & DCMI_INT_FRAME) != 0U) {
      prv_jpeg_done(dcmi);
    }
    pbl_irq_unlock();
  }
}

const struct pbl_camera_ops pbl_camera_sf32lb57_dcmi_ops = {
  .init = prv_init,
  .get_modes = prv_get_modes,
  .set_mode = prv_set_mode,
  .start = prv_start,
  .stop = prv_stop,
  .buffer_queued = prv_buffer_queued,
};

#include PBL_DT_INSTANCES(sifli_sf32lb57_dcmi)
