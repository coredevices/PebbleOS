/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/camera/sensor/ov2640.h>
#include <pbl/kernel/delay.h>
#include <pbl/logging/logging.h>
#include <pbl/util/misc.h>
#include <pbl/util/size.h>

PBL_LOG_MODULE_DEFINE(driver_camera_sensor_ov2640, CONFIG_DRIVER_CAMERA_LOG_LEVEL);

// Selects the registers the others address: the image processor or the sensor
#define REG_BANK        0xffU
#define REG_BANK_DSP    0x00U
#define REG_BANK_SENSOR 0x01U

/* Image processor */
#define DSP_QS               0x44U
#define DSP_CTRLI            0x50U
#define DSP_CTRLI_LP_DP      0x80U
#define DSP_CTRLI_V_DIV(n)   ((n) << 3)
#define DSP_CTRLI_H_DIV(n)   (n)
#define DSP_ZMOW             0x5aU
#define DSP_ZMOH             0x5bU
#define DSP_ZMHH             0x5cU
#define DSP_IMAGE_MODE       0xdaU
#define DSP_IMAGE_MODE_YUV   0x00U
#define DSP_IMAGE_MODE_LBYTE 0x01U
#define DSP_IMAGE_MODE_RGB   0x08U
#define DSP_IMAGE_MODE_JPEG  0x10U
#define DSP_RESET            0xe0U
#define DSP_RESET_DVP        0x04U
#define DSP_RESET_JPEG       0x10U

/* Sensor */
#define SENSOR_PIDH      0x0aU
#define SENSOR_COM7      0x12U
#define SENSOR_COM7_SRST 0x80U
#define SENSOR_MIDH      0x1cU
#define SENSOR_MIDL      0x1dU

#define MID  0x7fa2U
#define PIDH 0x26U

#define POWER_DELAY_MS 10U
#define RESET_DELAY_MS 20U

// The SVGA readout the output is scaled from
#define READOUT_WIDTH  800U
#define READOUT_HEIGHT 600U

// Quantization scale of the JPEG encoder, a lower one for larger frames of a higher quality
#define JPEG_QS 12U

// Sensor at SVGA and 24 MHz, with the tuning of the image processor
static const uint8_t s_init[][2] = {
  {0xff, 0x00}, {0x2c, 0xff}, {0x2e, 0xdf}, {0xff, 0x01}, {0x3c, 0x32}, {0x11, 0x00}, {0x09, 0x02},
  {0x04, 0xd8}, {0x13, 0xe5}, {0x14, 0x48}, {0x2c, 0x0c}, {0x33, 0x78}, {0x3a, 0x33}, {0x3b, 0xfb},
  {0x3e, 0x00}, {0x43, 0x11}, {0x16, 0x10}, {0x39, 0x92}, {0x35, 0xda}, {0x22, 0x1a}, {0x37, 0xc3},
  {0x23, 0x00}, {0x34, 0xc0}, {0x36, 0x1a}, {0x06, 0x88}, {0x07, 0xc0}, {0x0d, 0x87}, {0x0e, 0x41},
  {0x4c, 0x00}, {0x48, 0x00}, {0x5b, 0x00}, {0x42, 0x03}, {0x4a, 0x81}, {0x21, 0x99}, {0x24, 0x40},
  {0x25, 0x38}, {0x26, 0x82}, {0x5c, 0x00}, {0x63, 0x00}, {0x46, 0x22}, {0x0c, 0x3c}, {0x61, 0x70},
  {0x62, 0x80}, {0x7c, 0x05}, {0x20, 0x80}, {0x28, 0x30}, {0x6c, 0x00}, {0x6d, 0x80}, {0x6e, 0x00},
  {0x70, 0x02}, {0x71, 0x94}, {0x73, 0xc1}, {0x3d, 0x34}, {0x5a, 0x57}, {0x12, 0x40}, {0x17, 0x11},
  {0x18, 0x43}, {0x19, 0x00}, {0x1a, 0x4b}, {0x32, 0x09}, {0x37, 0xc0}, {0x4f, 0xca}, {0x50, 0xa8},
  {0x5a, 0x23}, {0x6d, 0x00}, {0x3d, 0x38}, {0xff, 0x00}, {0xe5, 0x7f}, {0xf9, 0xc0}, {0x41, 0x24},
  {0xe0, 0x14}, {0x76, 0xff}, {0x33, 0xa0}, {0x42, 0x20}, {0x43, 0x18}, {0x4c, 0x00}, {0x87, 0xd5},
  {0x88, 0x3f}, {0xd7, 0x03}, {0xd9, 0x10}, {0xd3, 0x82}, {0xc8, 0x08}, {0xc9, 0x80}, {0x7c, 0x00},
  {0x7d, 0x00}, {0x7c, 0x03}, {0x7d, 0x48}, {0x7d, 0x48}, {0x7c, 0x08}, {0x7d, 0x20}, {0x7d, 0x10},
  {0x7d, 0x0e}, {0x90, 0x00}, {0x91, 0x0e}, {0x91, 0x1a}, {0x91, 0x31}, {0x91, 0x5a}, {0x91, 0x69},
  {0x91, 0x75}, {0x91, 0x7e}, {0x91, 0x88}, {0x91, 0x8f}, {0x91, 0x96}, {0x91, 0xa3}, {0x91, 0xaf},
  {0x91, 0xc4}, {0x91, 0xd7}, {0x91, 0xe8}, {0x91, 0x20}, {0x92, 0x00}, {0x93, 0x06}, {0x93, 0xe3},
  {0x93, 0x05}, {0x93, 0x05}, {0x93, 0x00}, {0x93, 0x04}, {0x93, 0x00}, {0x93, 0x00}, {0x93, 0x00},
  {0x93, 0x00}, {0x93, 0x00}, {0x93, 0x00}, {0x93, 0x00}, {0x96, 0x00}, {0x97, 0x08}, {0x97, 0x19},
  {0x97, 0x02}, {0x97, 0x0c}, {0x97, 0x24}, {0x97, 0x30}, {0x97, 0x28}, {0x97, 0x26}, {0x97, 0x02},
  {0x97, 0x98}, {0x97, 0x80}, {0x97, 0x00}, {0x97, 0x00}, {0xc3, 0xed}, {0xa4, 0x00}, {0xa8, 0x00},
  {0xc5, 0x11}, {0xc6, 0x51}, {0xbf, 0x80}, {0xc7, 0x10}, {0xb6, 0x66}, {0xb8, 0xa5}, {0xb7, 0x64},
  {0xb9, 0x7c}, {0xb3, 0xaf}, {0xb4, 0x97}, {0xb5, 0xff}, {0xb0, 0xc5}, {0xb1, 0x94}, {0xb2, 0x0f},
  {0xc4, 0x5c}, {0xc0, 0x64}, {0xc1, 0x4b}, {0x8c, 0x00}, {0x86, 0x3d}, {0x50, 0x00}, {0x51, 0xc8},
  {0x52, 0x96}, {0x53, 0x00}, {0x54, 0x00}, {0x55, 0x00}, {0x5a, 0xc8}, {0x5b, 0x96}, {0x5c, 0x00},
  {0xd3, 0x02}, {0xc3, 0xed}, {0x7f, 0x00}, {0xda, 0x09}, {0xe5, 0x1f}, {0xe1, 0x67}, {0xe0, 0x00},
  {0xdd, 0x7f}, {0x05, 0x00},
};

const struct pbl_camera_mode pbl_camera_sensor_ov2640_modes[8] = {
  {.width = 320U, .height = 240U, .format = PBL_CAMERA_FORMAT_RGB565},
  {.width = 320U, .height = 240U, .format = PBL_CAMERA_FORMAT_YUYV},
  {.width = 160U, .height = 120U, .format = PBL_CAMERA_FORMAT_RGB565},
  {.width = 160U, .height = 120U, .format = PBL_CAMERA_FORMAT_YUYV},
  {.width = 320U, .height = 240U, .format = PBL_CAMERA_FORMAT_JPEG},
  {.width = 640U, .height = 480U, .format = PBL_CAMERA_FORMAT_JPEG},
  {.width = 800U, .height = 600U, .format = PBL_CAMERA_FORMAT_JPEG},
  {.width = 160U, .height = 120U, .format = PBL_CAMERA_FORMAT_JPEG},
};

static const struct pbl_camera_sensor_ov2640 *prv_ov2640(const struct pbl_camera_sensor *sensor) {
  return PBL_CONTAINER_OF(sensor, const struct pbl_camera_sensor_ov2640, sensor);
}

static int prv_power_on(const struct pbl_camera_sensor_ov2640 *ov) {
  int ret;

  ret = pbl_clk_enable(&ov->xvclk);
  if (ret != 0) {
    return ret;
  }

  if (pbl_gpio_is_connected(&ov->pwdn)) {
    (void)pbl_gpio_set(&ov->pwdn, false);
  }

  if (pbl_gpio_is_connected(&ov->resetb)) {
    (void)pbl_gpio_set(&ov->resetb, true);
    pbl_sleep_ms(POWER_DELAY_MS);
    (void)pbl_gpio_set(&ov->resetb, false);
  }

  pbl_sleep_ms(POWER_DELAY_MS);

  return 0;
}

static int prv_power_off(const struct pbl_camera_sensor_ov2640 *ov) {
  if (pbl_gpio_is_connected(&ov->pwdn)) {
    (void)pbl_gpio_set(&ov->pwdn, true);
  }

  return pbl_clk_disable(&ov->xvclk);
}

static int prv_configure(const struct pbl_camera_sensor_ov2640 *ov,
                         const struct pbl_camera_mode *mode) {
  uint16_t outw = mode->width / 4U;
  uint16_t outh = mode->height / 4U;
  bool jpeg = mode->format == PBL_CAMERA_FORMAT_JPEG;
  uint8_t reset = DSP_RESET_DVP;
  uint8_t image_mode;
  uint8_t div = 0U;
  int ret;

  // The scaler takes the readout halved until it is less than twice the output
  while ((READOUT_WIDTH >> (div + 1U)) >= mode->width &&
         (READOUT_HEIGHT >> (div + 1U)) >= mode->height) {
    div++;
  }

  ret = pbl_i2c_reg_write_byte(&ov->i2c, REG_BANK, REG_BANK_SENSOR);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_i2c_reg_write_byte(&ov->i2c, SENSOR_COM7, SENSOR_COM7_SRST);
  if (ret != 0) {
    return ret;
  }

  pbl_sleep_ms(RESET_DELAY_MS);

  for (size_t i = 0; i < PBL_ARRAY_SIZE(s_init); i++) {
    ret = pbl_i2c_reg_write_byte(&ov->i2c, s_init[i][0], s_init[i][1]);
    if (ret != 0) {
      return ret;
    }
  }

  // The table leaves the registers of the image processor selected
  if (jpeg) {
    image_mode = DSP_IMAGE_MODE_JPEG;
    reset |= DSP_RESET_JPEG;
  } else if (mode->format == PBL_CAMERA_FORMAT_RGB565) {
    image_mode = DSP_IMAGE_MODE_RGB | DSP_IMAGE_MODE_LBYTE;
  } else {
    image_mode = DSP_IMAGE_MODE_YUV;
  }

  const uint8_t regs[][2] = {
    {DSP_RESET, reset},
    {DSP_IMAGE_MODE, image_mode},
    {DSP_CTRLI, (uint8_t)(DSP_CTRLI_LP_DP | DSP_CTRLI_V_DIV(div) | DSP_CTRLI_H_DIV(div))},
    {DSP_ZMOW, (uint8_t)outw},
    {DSP_ZMOH, (uint8_t)outh},
    {DSP_ZMHH, (uint8_t)(((outw >> 8) & 0x03U) | ((outh >> 6) & 0x04U))},
  };
  // The encoder as the vendor sets it up, with HREF high for the bytes of a frame
  const uint8_t jpeg_regs[][2] = {
    {0xd7, 0x03},
    {0xe1, 0x77},
    {DSP_QS, JPEG_QS},
  };

  for (size_t i = 0; i < PBL_ARRAY_SIZE(regs); i++) {
    ret = pbl_i2c_reg_write_byte(&ov->i2c, regs[i][0], regs[i][1]);
    if (ret != 0) {
      return ret;
    }
  }

  for (size_t i = 0; jpeg && i < PBL_ARRAY_SIZE(jpeg_regs); i++) {
    ret = pbl_i2c_reg_write_byte(&ov->i2c, jpeg_regs[i][0], jpeg_regs[i][1]);
    if (ret != 0) {
      return ret;
    }
  }

  return pbl_i2c_reg_write_byte(&ov->i2c, DSP_RESET, 0x00U);
}

static int prv_init(const struct pbl_camera_sensor *sensor) {
  const struct pbl_camera_sensor_ov2640 *ov = prv_ov2640(sensor);
  uint8_t midh = 0U;
  uint8_t midl = 0U;
  uint8_t pidh = 0U;
  int ret;

  if (pbl_gpio_is_connected(&ov->pwdn)) {
    ret = pbl_gpio_configure(&ov->pwdn, PBL_GPIO_OUTPUT_ACTIVE);
    if (ret != 0) {
      return ret;
    }
  }

  if (pbl_gpio_is_connected(&ov->resetb)) {
    ret = pbl_gpio_configure(&ov->resetb, PBL_GPIO_OUTPUT_INACTIVE);
    if (ret != 0) {
      return ret;
    }
  }

  ret = prv_power_on(ov);
  if (ret != 0) {
    return ret;
  }

  ret = pbl_i2c_reg_write_byte(&ov->i2c, REG_BANK, REG_BANK_SENSOR);
  if (ret == 0) {
    ret = pbl_i2c_reg_read_byte(&ov->i2c, SENSOR_MIDH, &midh);
  }
  if (ret == 0) {
    ret = pbl_i2c_reg_read_byte(&ov->i2c, SENSOR_MIDL, &midl);
  }
  if (ret == 0) {
    ret = pbl_i2c_reg_read_byte(&ov->i2c, SENSOR_PIDH, &pidh);
  }

  (void)prv_power_off(ov);

  if (ret != 0) {
    PBL_LOG_ERR("%s: no answer (%d)", sensor->dev.name, ret);
    return ret;
  }

  if ((((uint16_t)midh << 8) | midl) != MID || pidh != PIDH) {
    PBL_LOG_ERR("%s: unknown sensor %02x%02x:%02x", sensor->dev.name, midh, midl, pidh);
    return -ENODEV;
  }

  return 0;
}

static int prv_start(const struct pbl_camera_sensor *sensor, const struct pbl_camera_mode *mode) {
  const struct pbl_camera_sensor_ov2640 *ov = prv_ov2640(sensor);
  int ret;

  ret = prv_power_on(ov);
  if (ret != 0) {
    return ret;
  }

  ret = prv_configure(ov, mode);
  if (ret != 0) {
    (void)prv_power_off(ov);
  }

  return ret;
}

static int prv_stop(const struct pbl_camera_sensor *sensor) {
  return prv_power_off(prv_ov2640(sensor));
}

const struct pbl_camera_sensor_ops pbl_camera_sensor_ov2640_ops = {
  .init = prv_init,
  .start = prv_start,
  .stop = prv_stop,
};

#include PBL_DT_INSTANCES(ovti_ov2640)
