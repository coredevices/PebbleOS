/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <errno.h>
#include <stdint.h>

#include <pebble/api/storage.h>

static inline status_t status_from_errno(int err) {
  switch (err) {
    case 0:
      return S_SUCCESS;
    case -ENOENT:
      return E_DOES_NOT_EXIST;
    case -EBUSY:
      return E_BUSY;
    case -EMFILE:
      return E_OUT_OF_RESOURCES;
    case -ENOSPC:
      return E_OUT_OF_STORAGE;
    case -ENOMEM:
      return E_OUT_OF_MEMORY;
    case -EINVAL:
    case -ENAMETOOLONG:
      return E_INVALID_ARGUMENT;
    case -ERANGE:
    case -EFBIG:
      return E_RANGE;
    default:
      return E_INTERNAL;
  }
}
