/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

// XXXXXXXX-328E-0FBB-C642-1AA6699BDADA in NimBLE byte order.
#define ATS_UUID(id)                                                                          \
  BLE_UUID128_DECLARE(0xda, 0xda, 0x9b, 0x69, 0xa6, 0x1a, 0x42, 0xc6, 0xbb, 0x0f, 0x8e, 0x32, \
                      (id), 0x00, 0x00, 0x50)

// Keep the notification service definition identical in normal and recovery firmware.
static const struct ble_gatt_svc_def s_an_transport_svc[] = {
  {
    .type = BLE_GATT_SVC_TYPE_PRIMARY,
    .uuid = ATS_UUID(0x00),
    .characteristics =
        (struct ble_gatt_chr_def[]){
          {
            .uuid = ATS_UUID(0x01),
            .access_cb = prv_access_tx,
            // READ_ENC gates both the read and the CCCD write to an encrypted link.
            .flags = BLE_GATT_CHR_F_NOTIFY | BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_READ_ENC,
            .val_handle = &s_tx_notify_handle,
          },
          {
            .uuid = ATS_UUID(0x02),
            .access_cb = prv_access_rx_write,
            .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_ENC,
            .val_handle = &s_rx_write_handle,
          },
          {
            0,
          },
        },
  },
  {
    0,
  },
};
