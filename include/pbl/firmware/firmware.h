/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stddef.h>
#include <stdint.h>

/**
 * @defgroup firmware Firmware
 * @ingroup subsys
 * @brief Blobs that drivers load into their hardware, by name.
 *
 * A driver asks for the blob its device needs, such as an FPGA bitstream or a controller patch,
 * by a name that does not tell where the blob comes from. The blobs listed in
 * @c CONFIG_FIRMWARE_BUILTIN are built into the image.
 *
 * @code{.c}
 * struct pbl_firmware fw;
 *
 * ret = pbl_firmware_request("vendor/part.bin", &fw);
 * if (ret != 0) {
 *   return ret;
 * }
 * ret = prv_load(fw.data, fw.size);
 * pbl_firmware_release(&fw);
 * @endcode
 * @{
 */

/** @brief Blob, valid until released. */
struct pbl_firmware {
  /** Contents. */
  const uint8_t *data;
  /** Size of @ref data, in bytes. */
  size_t size;
};

/** @cond INTERNAL_HIDDEN */
struct pbl_firmware_builtin {
  const char *name;
  const uint8_t *data;
  size_t size;
};

extern const struct pbl_firmware_builtin pbl_firmware_builtins[];
extern const size_t pbl_firmware_num_builtins;
/** @endcond */

/**
 * @brief Get a blob.
 *
 * @param name Name of the blob, a path such as @c "vendor/part.bin".
 * @param[out] fw The blob, to give back with pbl_firmware_release().
 * @retval 0 Success.
 * @retval -ENOENT No blob of that name.
 */
int pbl_firmware_request(const char *name, struct pbl_firmware *fw);

/**
 * @brief Give back a blob.
 *
 * Its contents are no longer valid afterwards.
 *
 * @param fw Blob from pbl_firmware_request().
 */
void pbl_firmware_release(struct pbl_firmware *fw);

/** @} */
