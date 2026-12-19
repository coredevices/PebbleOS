/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>

#include <pbl/drivers/spi/driver.h>
#include <pbl/kernel/sem.h>
#include <pbl/kernel/types.h>
#include <pbl/logging/logging.h>
#include <pbl/pm_runtime.h>
#include <pbl/util/misc.h>

PBL_LOG_MODULE_DEFINE(driver_spi, CONFIG_DRIVER_SPI_LOG_LEVEL);

static int prv_runtime_suspend(const struct pbl_device *dev) {
  const struct pbl_spi_bus *bus = PBL_CONTAINER_OF(dev, const struct pbl_spi_bus, dev);

  return (bus->ops->runtime_suspend != nullptr) ? bus->ops->runtime_suspend(bus) : 0;
}

static int prv_runtime_resume(const struct pbl_device *dev) {
  const struct pbl_spi_bus *bus = PBL_CONTAINER_OF(dev, const struct pbl_spi_bus, dev);

  return (bus->ops->runtime_resume != nullptr) ? bus->ops->runtime_resume(bus) : 0;
}

static const struct pbl_dev_pm_ops s_pm_ops = {
  .runtime_suspend = prv_runtime_suspend,
  .runtime_resume = prv_runtime_resume,
};

PBL_DEVICE_CLASS_PM_DEFINE(pbl_spi_bus_class, "spi", &s_pm_ops);

struct prv_sync {
  struct pbl_sem done;
  int status;
};

int pbl_spi_bus_dev_init(const struct pbl_device *dev) {
  const struct pbl_spi_bus *bus = PBL_CONTAINER_OF(dev, const struct pbl_spi_bus, dev);

  int ret;

  *bus->state = (struct pbl_spi_bus_state){0};
  pbl_sem_init(&bus->state->lock, 1, 1);

  ret = bus->ops->init(bus);
  if (ret != 0) {
    return ret;
  }

  ret = prv_runtime_resume(dev);
  if (ret != 0) {
    return ret;
  }

  pbl_pm_runtime_set_active(dev);
  pbl_pm_runtime_enable(dev);

  return 0;
}

// Takes the bus lock and powers the bus up
static int prv_lock(const struct pbl_spi_bus *bus) {
  int ret;

  (void)pbl_sem_take(&bus->state->lock, PBL_FOREVER);

  ret = pbl_pm_runtime_resume_and_get(&bus->dev);
  if (ret != 0) {
    pbl_sem_give(&bus->state->lock);
  }

  return ret;
}

static void prv_unlock(const struct pbl_spi_bus *bus) {
  pbl_pm_runtime_put(&bus->dev);
  pbl_sem_give(&bus->state->lock);
}

// The device mode sets the polarity, not the GPIO flags, as Linux does for cs-gpios
static bool prv_cs_level(const struct pbl_spi_dev *dev, bool active) {
  return active == ((dev->mode & PBL_SPI_CS_HIGH) != 0U);
}

static void prv_cs_set(const struct pbl_spi_dev *dev, bool active) {
  const struct pbl_gpio *cs = &dev->bus->cs_gpios[dev->cs];

  (void)pbl_gpio_set_raw(cs, prv_cs_level(dev, active));
}

static void prv_end(const struct pbl_spi_bus *bus) {
  if (bus->state->holder != nullptr) {
    return;
  }

  prv_cs_set(bus->state->dev, false);
  bus->ops->disable(bus);
  prv_unlock(bus);
}

void pbl_spi_bus_complete(const struct pbl_spi_bus *bus, int status) {
  struct pbl_spi_bus_state *state = bus->state;
  pbl_spi_callback_t cb = state->cb;
  void *arg = state->arg;

  if (status == 0 && ++state->idx < state->num_xfers) {
    status = bus->ops->start(bus, &state->xfers[state->idx]);
    if (status == 0) {
      return;
    }
  }

  prv_end(bus);
  cb(status, arg);
}

static int prv_validate(const struct pbl_spi_dev *dev, const struct pbl_spi_xfer *xfers,
                        size_t num_xfers) {
  if (dev->cs >= dev->bus->num_cs || num_xfers == 0U) {
    return -EINVAL;
  }

  for (size_t i = 0U; i < num_xfers; i++) {
    if (xfers[i].len == 0U) {
      return -EINVAL;
    }
  }

  return 0;
}

int pbl_spi_setup(const struct pbl_spi_dev *dev) {
  const struct pbl_spi_bus *bus = dev->bus;
  const struct pbl_gpio *cs;
  int ret;

  if (!pbl_device_is_ready(&bus->dev)) {
    return -ENODEV;
  }

  if (dev->cs >= bus->num_cs) {
    return -EINVAL;
  }

  ret = prv_lock(bus);
  if (ret != 0) {
    return ret;
  }
  ret = bus->ops->configure(bus, dev);
  prv_unlock(bus);
  if (ret != 0) {
    return ret;
  }

  cs = &bus->cs_gpios[dev->cs];
  ret = pbl_gpio_init(cs);
  if (ret != 0) {
    return ret;
  }

  return pbl_gpio_configure(cs,
                            prv_cs_level(dev, false) ? PBL_GPIO_OUTPUT_HIGH : PBL_GPIO_OUTPUT_LOW);
}

int pbl_spi_hold(const struct pbl_spi_dev *dev) {
  const struct pbl_spi_bus *bus = dev->bus;
  struct pbl_spi_bus_state *state = bus->state;
  int ret;

  if (!pbl_device_is_ready(&bus->dev)) {
    return -ENODEV;
  }

  if (dev->cs >= bus->num_cs) {
    return -EINVAL;
  }

  ret = prv_lock(bus);
  if (ret != 0) {
    return ret;
  }

  ret = bus->ops->configure(bus, dev);
  if (ret != 0) {
    prv_unlock(bus);
    return ret;
  }

  state->holder = dev;
  bus->ops->enable(bus);

  return 0;
}

void pbl_spi_cs_set(const struct pbl_spi_dev *dev, bool active) {
  prv_cs_set(dev, active);
}

void pbl_spi_release(const struct pbl_spi_dev *dev) {
  const struct pbl_spi_bus *bus = dev->bus;

  prv_cs_set(dev, false);
  bus->state->holder = nullptr;
  bus->ops->disable(bus);
  prv_unlock(bus);
}

int pbl_spi_transfer_async(const struct pbl_spi_dev *dev, const struct pbl_spi_xfer *xfers,
                           size_t num_xfers, pbl_spi_callback_t cb, void *arg) {
  const struct pbl_spi_bus *bus = dev->bus;
  struct pbl_spi_bus_state *state = bus->state;
  bool held = state->holder == dev;
  int ret;

  if (!pbl_device_is_ready(&bus->dev)) {
    return -ENODEV;
  }

  ret = prv_validate(dev, xfers, num_xfers);
  if (ret != 0) {
    return ret;
  }

  if (!held) {
    ret = prv_lock(bus);
    if (ret != 0) {
      return ret;
    }

    ret = bus->ops->configure(bus, dev);
    if (ret != 0) {
      prv_unlock(bus);
      return ret;
    }
  }

  state->dev = dev;
  state->xfers = xfers;
  state->num_xfers = num_xfers;
  state->idx = 0U;
  state->cb = cb;
  state->arg = arg;

  if (!held) {
    bus->ops->enable(bus);
    prv_cs_set(dev, true);
  }

  ret = bus->ops->start(bus, &xfers[0]);
  if (ret != 0) {
    prv_end(bus);
  }

  return ret;
}

static void prv_sync_complete(int status, void *arg) {
  struct prv_sync *sync = arg;

  sync->status = status;
  pbl_sem_give(&sync->done);
}

int pbl_spi_transfer(const struct pbl_spi_dev *dev, const struct pbl_spi_xfer *xfers,
                     size_t num_xfers) {
  struct prv_sync sync;
  int ret;

  pbl_sem_init(&sync.done, 0, 1);

  ret = pbl_spi_transfer_async(dev, xfers, num_xfers, prv_sync_complete, &sync);
  if (ret == 0) {
    (void)pbl_sem_take(&sync.done, PBL_FOREVER);
    ret = sync.status;
  }

  pbl_sem_deinit(&sync.done);

  if (ret != 0) {
    PBL_LOG_DBG("Transfer on %s failed (%d)", pbl_device_name(&dev->bus->dev), ret);
  }

  return ret;
}
