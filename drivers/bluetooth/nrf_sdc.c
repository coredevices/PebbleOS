/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdatomic.h>
#include <string.h>

#include <pbl/devicetree.h>
#include <pbl/drivers/bt_hci/nrf_sdc.h>
#include <pbl/drivers/rng.h>
#include <pbl/kernel/fatal.h>
#include <pbl/kernel/sem.h>
#include <pbl/kernel/thread.h>
#include <pbl/logging/logging.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>

#include <mpsl_pbl.h>
#include <sdc.h>
#include <sdc_hci.h>
#include <sdc_hci_cmd_controller_baseband.h>
#include <sdc_hci_cmd_info_params.h>
#include <sdc_hci_cmd_le.h>
#include <sdc_hci_cmd_link_control.h>
#include <sdc_hci_cmd_status_params.h>
#include <sdc_soc.h>

PBL_LOG_MODULE_DEFINE(driver_bt_hci_nrf_sdc, CONFIG_DRIVER_BT_HCI_LOG_LEVEL);

#define PACKET_SIZE 251U

#define EVT_CMD_COMPLETE 0x0eU
#define EVT_CMD_STATUS   0x0fU

#define STATUS_SUCCESS     0x00U
#define STATUS_UNKNOWN_CMD 0x01U

#define CMD_HDR_LEN 3U
// Event header, then the Command Complete parameters ahead of the return parameters
#define CC_HDR_LEN (2U + 4U)
#define CS_LEN     4U

#define EVT_TIMEOUT_MS 1000U

// Received packets, behind their H4 type, from where the controller writes them aligned
#define RX_OFF 4U

static struct pbl_thread s_thread;
PBL_THREAD_STACK_DEFINE(s_stack, CONFIG_BT_HCI_NRF_SDC_THREAD_STACK_SIZE);
static bool s_initialized;
static bool s_thread_started;

static PBL_SEM_DEFINE(s_wake, 0, 1);
// Taken while the answer to a command waits to be handed over
static PBL_SEM_DEFINE(s_evt_free, 1, 1);

static uint8_t s_mem[CONFIG_BT_HCI_NRF_SDC_MEM_SIZE] PBL_ALIGNED(8);
static uint8_t s_rx[RX_OFF + HCI_MSG_BUFFER_MAX_SIZE] PBL_ALIGNED(4);
static uint8_t s_tx[PBL_MAX(HCI_DATA_PACKET_MAX_SIZE, HCI_CMD_PACKET_MAX_SIZE)] PBL_ALIGNED(4);
static uint8_t
    s_evt[1U + CC_HDR_LEN + sizeof(sdc_hci_cmd_ip_read_local_supported_commands_return_t)];

// What is being handed over, and how far
static const uint8_t *s_out;
static size_t s_out_len;
static size_t s_out_pos;

static size_t s_evt_len;
static atomic_bool s_evt_pending;

static uint8_t s_tx_type;
static size_t s_tx_len;
static size_t s_tx_pos;

// The commands the dispatcher below takes
static const sdc_hci_cmd_ip_read_local_supported_commands_return_t s_supported = {
  .params = {
    .hci_disconnect = 1,
    .hci_read_remote_version_information = 1,
    .hci_set_event_mask = 1,
    .hci_reset = 1,
    .hci_read_transmit_power_level = 1,
    .hci_set_controller_to_host_flow_control = 1,
    .hci_host_buffer_size = 1,
    .hci_host_number_of_completed_packets = 1,
    .hci_read_local_version_information = 1,
    .hci_read_local_supported_features = 1,
    .hci_read_bd_addr = 1,
    .hci_read_rssi = 1,
    .hci_set_event_mask_page_2 = 1,
    .hci_read_authenticated_payload_timeout = 1,
    .hci_write_authenticated_payload_timeout = 1,
    .hci_le_set_event_mask = 1,
    .hci_le_read_buffer_size_v1 = 1,
    .hci_le_read_local_supported_features = 1,
    .hci_le_set_random_address = 1,
    .hci_le_set_advertising_parameters = 1,
    .hci_le_read_advertising_physical_channel_tx_power = 1,
    .hci_le_set_advertising_data = 1,
    .hci_le_set_scan_response_data = 1,
    .hci_le_set_advertising_enable = 1,
    .hci_le_read_filter_accept_list_size = 1,
    .hci_le_clear_filter_accept_list = 1,
    .hci_le_add_device_to_filter_accept_list = 1,
    .hci_le_remove_device_from_filter_accept_list = 1,
    .hci_le_read_channel_map = 1,
    .hci_le_read_remote_features = 1,
    .hci_le_encrypt = 1,
    .hci_le_rand = 1,
    .hci_le_long_term_key_request_reply = 1,
    .hci_le_long_term_key_request_negative_reply = 1,
    .hci_le_set_data_length = 1,
    .hci_le_read_suggested_default_data_length = 1,
    .hci_le_write_suggested_default_data_length = 1,
    .hci_le_add_device_to_resolving_list = 1,
    .hci_le_remove_device_from_resolving_list = 1,
    .hci_le_clear_resolving_list = 1,
    .hci_le_read_resolving_list_size = 1,
    .hci_le_set_address_resolution_enable = 1,
    .hci_le_set_resolvable_private_address_timeout = 1,
    .hci_le_read_maximum_data_length = 1,
    .hci_le_read_phy = 1,
    .hci_le_set_default_phy = 1,
    .hci_le_set_phy = 1,
    .hci_le_read_transmit_power = 1,
    .hci_le_set_privacy_mode = 1,
#ifdef CONFIG_BT_HCI_NRF_SDC_MULTIROLE
    .hci_le_set_scan_parameters = 1,
    .hci_le_set_scan_enable = 1,
    .hci_le_create_connection = 1,
    .hci_le_create_connection_cancel = 1,
    .hci_le_connection_update = 1,
    .hci_le_set_host_channel_classification = 1,
    .hci_le_enable_encryption = 1,
#endif
  },
};

#define OP(name) SDC_HCI_OPCODE_CMD_##name

// Command Complete, with no return parameters, or with the function's
#define CC(name, fn)                   \
  case OP(name):                       \
    status = sdc_hci_cmd_##fn(params); \
    break;
#define CC_V(name, fn)           \
  case OP(name):                 \
    status = sdc_hci_cmd_##fn(); \
    break;
#define CC_R(name, fn)                             \
  case OP(name):                                   \
    status = sdc_hci_cmd_##fn((void *)rp);         \
    *rp_len = sizeof(sdc_hci_cmd_##fn##_return_t); \
    break;
#define CC_PR(name, fn)                            \
  case OP(name):                                   \
    status = sdc_hci_cmd_##fn(params, (void *)rp); \
    *rp_len = sizeof(sdc_hci_cmd_##fn##_return_t); \
    break;
// Command Status
#define CS(name, fn)                   \
  case OP(name):                       \
    status = sdc_hci_cmd_##fn(params); \
    *cs = true;                        \
    break;

static uint8_t prv_dispatch(uint16_t opcode, const void *params, uint8_t *rp, size_t *rp_len,
                            bool *cs) {
  uint8_t status;

  switch (opcode) {
    CS(LC_DISCONNECT, lc_disconnect)
    CS(LC_READ_REMOTE_VERSION_INFORMATION, lc_read_remote_version_information)

    CC(CB_SET_EVENT_MASK, cb_set_event_mask)
    CC_V(CB_RESET, cb_reset)
    CC_PR(CB_READ_TRANSMIT_POWER_LEVEL, cb_read_transmit_power_level)
    CC(CB_SET_CONTROLLER_TO_HOST_FLOW_CONTROL, cb_set_controller_to_host_flow_control)
    CC(CB_HOST_BUFFER_SIZE, cb_host_buffer_size)
    CC(CB_HOST_NUMBER_OF_COMPLETED_PACKETS, cb_host_number_of_completed_packets)
    CC(CB_SET_EVENT_MASK_PAGE_2, cb_set_event_mask_page_2)
    CC_PR(CB_READ_AUTHENTICATED_PAYLOAD_TIMEOUT, cb_read_authenticated_payload_timeout)
    CC_PR(CB_WRITE_AUTHENTICATED_PAYLOAD_TIMEOUT, cb_write_authenticated_payload_timeout)

    CC_R(IP_READ_LOCAL_VERSION_INFORMATION, ip_read_local_version_information)
    CC_R(IP_READ_LOCAL_SUPPORTED_FEATURES, ip_read_local_supported_features)
    CC_R(IP_READ_BD_ADDR, ip_read_bd_addr)
    case OP(IP_READ_LOCAL_SUPPORTED_COMMANDS):
      memcpy(rp, &s_supported, sizeof(s_supported));
      *rp_len = sizeof(s_supported);
      status = STATUS_SUCCESS;
      break;

      CC_PR(SP_READ_RSSI, sp_read_rssi)

      CC(LE_SET_EVENT_MASK, le_set_event_mask)
      CC_R(LE_READ_BUFFER_SIZE, le_read_buffer_size)
      CC_R(LE_READ_LOCAL_SUPPORTED_FEATURES, le_read_local_supported_features)
      CC(LE_SET_RANDOM_ADDRESS, le_set_random_address)
      CC(LE_SET_ADV_PARAMS, le_set_adv_params)
      CC_R(LE_READ_ADV_PHYSICAL_CHANNEL_TX_POWER, le_read_adv_physical_channel_tx_power)
      CC(LE_SET_ADV_DATA, le_set_adv_data)
      CC(LE_SET_SCAN_RESPONSE_DATA, le_set_scan_response_data)
      CC(LE_SET_ADV_ENABLE, le_set_adv_enable)
      CC_R(LE_READ_FILTER_ACCEPT_LIST_SIZE, le_read_filter_accept_list_size)
      CC_V(LE_CLEAR_FILTER_ACCEPT_LIST, le_clear_filter_accept_list)
      CC(LE_ADD_DEVICE_TO_FILTER_ACCEPT_LIST, le_add_device_to_filter_accept_list)
      CC(LE_REMOVE_DEVICE_FROM_FILTER_ACCEPT_LIST, le_remove_device_from_filter_accept_list)
      CC_PR(LE_READ_CHANNEL_MAP, le_read_channel_map)
      CS(LE_READ_REMOTE_FEATURES, le_read_remote_features)
      CC_PR(LE_ENCRYPT, le_encrypt)
      CC_R(LE_RAND, le_rand)
      CC_PR(LE_LONG_TERM_KEY_REQUEST_REPLY, le_long_term_key_request_reply)
      CC_PR(LE_LONG_TERM_KEY_REQUEST_NEGATIVE_REPLY, le_long_term_key_request_negative_reply)
      CC_PR(LE_SET_DATA_LENGTH, le_set_data_length)
      CC_R(LE_READ_SUGGESTED_DEFAULT_DATA_LENGTH, le_read_suggested_default_data_length)
      CC(LE_WRITE_SUGGESTED_DEFAULT_DATA_LENGTH, le_write_suggested_default_data_length)
      CC(LE_ADD_DEVICE_TO_RESOLVING_LIST, le_add_device_to_resolving_list)
      CC(LE_REMOVE_DEVICE_FROM_RESOLVING_LIST, le_remove_device_from_resolving_list)
      CC_V(LE_CLEAR_RESOLVING_LIST, le_clear_resolving_list)
      CC_R(LE_READ_RESOLVING_LIST_SIZE, le_read_resolving_list_size)
      CC(LE_SET_ADDRESS_RESOLUTION_ENABLE, le_set_address_resolution_enable)
      CC(LE_SET_RESOLVABLE_PRIVATE_ADDRESS_TIMEOUT, le_set_resolvable_private_address_timeout)
      CC_R(LE_READ_MAX_DATA_LENGTH, le_read_max_data_length)
      CC_PR(LE_READ_PHY, le_read_phy)
      CC(LE_SET_DEFAULT_PHY, le_set_default_phy)
      CS(LE_SET_PHY, le_set_phy)
      CC_R(LE_READ_TRANSMIT_POWER, le_read_transmit_power)
      CC(LE_SET_PRIVACY_MODE, le_set_privacy_mode)

#ifdef CONFIG_BT_HCI_NRF_SDC_MULTIROLE
      CC(LE_SET_SCAN_PARAMS, le_set_scan_params)
      CC(LE_SET_SCAN_ENABLE, le_set_scan_enable)
      CS(LE_CREATE_CONN, le_create_conn)
      CC_V(LE_CREATE_CONN_CANCEL, le_create_conn_cancel)
      CS(LE_CONN_UPDATE, le_conn_update)
      CC(LE_SET_HOST_CHANNEL_CLASSIFICATION, le_set_host_channel_classification)
      CS(LE_ENABLE_ENCRYPTION, le_enable_encryption)
#endif

    default:
      status = STATUS_UNKNOWN_CMD;
      break;
  }

  return status;
}

// Hands over the next piece: false once the host takes no more, or there is nothing
static bool prv_rx_next(const struct pbl_bt_hci *hci) {
  uint8_t type;
  int32_t ret;

  if (s_out_pos < s_out_len) {
    s_out_pos += pbl_bt_hci_rx(hci, &s_out[s_out_pos], s_out_len - s_out_pos);
    if (s_out_pos < s_out_len) {
      return false;
    }
    if (s_out == s_evt) {
      pbl_sem_give(&s_evt_free);
    }
    s_out_len = 0U;
    s_out_pos = 0U;
  }

  if (atomic_exchange(&s_evt_pending, false)) {
    s_out = s_evt;
    s_out_len = s_evt_len;
    return true;
  }

  mpsl_pbl_lock();
  ret = sdc_hci_get(&s_rx[RX_OFF], &type);
  mpsl_pbl_unlock();
  if (ret != 0) {
    return false;
  }

  if (type == SDC_HCI_MSG_TYPE_EVT) {
    s_rx[RX_OFF - 1U] = PBL_BT_HCI_H4_EVT;
    s_out_len = 1U + 2U + s_rx[RX_OFF + 1U];
  } else if (type == SDC_HCI_MSG_TYPE_DATA) {
    s_rx[RX_OFF - 1U] = PBL_BT_HCI_H4_ACL;
    s_out_len = 1U + 4U + pbl_get_le16(&s_rx[RX_OFF + 2U]);
  } else {
    return true;
  }
  s_out = &s_rx[RX_OFF - 1U];

  return true;
}

static void prv_thread_main(void *arg) {
  const struct pbl_bt_hci *hci = arg;

  while (true) {
    (void)pbl_sem_take(&s_wake, PBL_FOREVER);
    while (prv_rx_next(hci)) {
    }
  }
}

static void prv_sdc_callback(void) {
  pbl_sem_give(&s_wake);
}

static void prv_fault(const char *file, const uint32_t line) {
  pbl_panic_at(file, (int)line, "Controller fault");
}

static void prv_rand(uint8_t *buf, uint8_t len) {
  if (pbl_rng_read(RNG, buf, len) != 0) {
    pbl_panic("Controller entropy failed");
  }
}

static int32_t prv_cfg(uint8_t type, const sdc_cfg_t *cfg) {
  return sdc_cfg_set(SDC_DEFAULT_RESOURCE_CFG_TAG, type, cfg);
}

static int prv_configure(void) {
  sdc_cfg_t cfg;
  int32_t mem = 0;

  sdc_support_adv();
  sdc_support_peripheral();
  sdc_support_dle_peripheral();
  sdc_support_le_2m_phy();
  sdc_support_phy_update_peripheral();
#ifdef CONFIG_BT_HCI_NRF_SDC_MULTIROLE
  sdc_support_scan();
  sdc_support_central();
  sdc_support_dle_central();
  sdc_support_phy_update_central();
#endif

  cfg = (sdc_cfg_t){.peripheral_count = {.count = 1U}};
  mem = prv_cfg(SDC_CFG_TYPE_PERIPHERAL_COUNT, &cfg);
#ifdef CONFIG_BT_HCI_NRF_SDC_MULTIROLE
  if (mem >= 0) {
    cfg = (sdc_cfg_t){.central_count = {.count = 1U}};
    mem = prv_cfg(SDC_CFG_TYPE_CENTRAL_COUNT, &cfg);
  }
#endif
  if (mem >= 0) {
    cfg = (sdc_cfg_t){
      .buffer_cfg = {
        .tx_packet_size = PACKET_SIZE,
        .rx_packet_size = PACKET_SIZE,
        .tx_packet_count = CONFIG_BT_HCI_NRF_SDC_TX_PACKETS,
        .rx_packet_count = CONFIG_BT_HCI_NRF_SDC_RX_PACKETS,
      }
    };
    mem = prv_cfg(SDC_CFG_TYPE_BUFFER_CFG, &cfg);
  }
  if (mem >= 0) {
    cfg = (sdc_cfg_t){.adv_count = {.count = 1U}};
    mem = prv_cfg(SDC_CFG_TYPE_ADV_COUNT, &cfg);
  }
  if (mem < 0) {
    PBL_LOG_ERR("Controller configuration failed (%d)", (int)mem);
    return -EINVAL;
  }

  if ((size_t)mem > sizeof(s_mem)) {
    PBL_LOG_ERR("Controller needs %d bytes, has %u", (int)mem, (unsigned int)sizeof(s_mem));
    return -ENOMEM;
  }

  PBL_LOG_DBG("Controller memory: %d of %u bytes", (int)mem, (unsigned int)sizeof(s_mem));

  return 0;
}

static int prv_init(void) {
  static const sdc_rand_source_t rand = {.rand_poll = prv_rand};
  int32_t ret;

  ret = sdc_init(prv_fault);
  if (ret != 0) {
    PBL_LOG_ERR("Controller init failed (%d)", (int)ret);
    return -EIO;
  }

  ret = prv_configure();
  if (ret != 0) {
    return (int)ret;
  }

  ret = sdc_rand_source_register(&rand);
  if (ret != 0) {
    PBL_LOG_ERR("Controller entropy failed (%d)", (int)ret);
    return -EIO;
  }

  return 0;
}

static int prv_open(const struct pbl_bt_hci *hci) {
  int32_t ret = 0;

  // An answer left over from before the close
  if ((s_out == s_evt && s_out_len != 0U) || atomic_exchange(&s_evt_pending, false)) {
    pbl_sem_give(&s_evt_free);
  }
  s_out_len = 0U;
  s_out_pos = 0U;

  mpsl_pbl_lock();
  if (!s_initialized) {
    ret = prv_init();
    s_initialized = (ret == 0);
  }
  if (ret == 0) {
    ret = sdc_enable(prv_sdc_callback, s_mem);
    if (ret != 0) {
      PBL_LOG_ERR("Controller enable failed (%d)", (int)ret);
      ret = -EIO;
    }
  }
  mpsl_pbl_unlock();

  if (ret != 0) {
    return (int)ret;
  }

  if (!s_thread_started) {
    struct pbl_thread_attr attr = {
      .name = "SDC",
      .entry = prv_thread_main,
      .arg = (void *)hci,
      .prio = CONFIG_BT_HCI_NRF_SDC_THREAD_PRIO,
      .privileged = true,
      .stack = s_stack,
      .stack_size = sizeof(s_stack),
    };

    ret = pbl_thread_create(&s_thread, &attr);
    s_thread_started = (ret == 0);
  }

  return (int)ret;
}

static int prv_close(const struct pbl_bt_hci *hci) {
  int32_t ret;

  mpsl_pbl_lock();
  ret = sdc_disable();
  mpsl_pbl_unlock();

  return (ret == 0) ? 0 : -EIO;
}

static void prv_rx_resume(const struct pbl_bt_hci *hci) {
  pbl_sem_give(&s_wake);
}

static int prv_tx_begin(const struct pbl_bt_hci *hci, uint8_t type, size_t len) {
  if (type != PBL_BT_HCI_H4_CMD && type != PBL_BT_HCI_H4_ACL) {
    return -ENOTSUP;
  }
  if (len > sizeof(s_tx)) {
    return -EMSGSIZE;
  }

  s_tx_type = type;
  s_tx_len = len;
  s_tx_pos = 0U;

  return 0;
}

static int prv_tx_write(const struct pbl_bt_hci *hci, const void *data, size_t len) {
  if (len > s_tx_len - s_tx_pos) {
    return -EINVAL;
  }

  memcpy(&s_tx[s_tx_pos], data, len);
  s_tx_pos += len;

  return 0;
}

// Runs the command, and queues its answer for the thread to hand over
static int prv_command(void) {
  const uint16_t opcode = pbl_get_le16(s_tx);
  uint8_t *ev = &s_evt[1];
  size_t rp_len = 0U;
  bool cs = false;
  uint8_t status;

  if (s_tx_len < CMD_HDR_LEN || s_tx_len != CMD_HDR_LEN + s_tx[2]) {
    return -EINVAL;
  }

  if (pbl_sem_take(&s_evt_free, PBL_MSEC(EVT_TIMEOUT_MS)) != 0) {
    return -ETIMEDOUT;
  }

  mpsl_pbl_lock();
  status = prv_dispatch(opcode, &s_tx[CMD_HDR_LEN], &ev[CC_HDR_LEN], &rp_len, &cs);
  mpsl_pbl_unlock();

  // The host flow control command is answered only when it fails
  if (opcode == OP(CB_HOST_NUMBER_OF_COMPLETED_PACKETS) && status == STATUS_SUCCESS) {
    pbl_sem_give(&s_evt_free);
    return 0;
  }

  s_evt[0] = PBL_BT_HCI_H4_EVT;
  if (cs) {
    ev[0] = EVT_CMD_STATUS;
    ev[1] = CS_LEN;
    ev[2] = status;
    ev[3] = 1U;
    pbl_put_le16(opcode, &ev[4]);
  } else {
    ev[0] = EVT_CMD_COMPLETE;
    ev[1] = (uint8_t)(4U + rp_len);
    ev[2] = 1U;
    pbl_put_le16(opcode, &ev[3]);
    ev[5] = status;
  }
  s_evt_len = 1U + 2U + ev[1];

  atomic_store(&s_evt_pending, true);
  pbl_sem_give(&s_wake);

  return 0;
}

static int prv_tx_end(const struct pbl_bt_hci *hci) {
  int32_t ret;

  if (s_tx_pos != s_tx_len) {
    return -EINVAL;
  }

  if (s_tx_type == PBL_BT_HCI_H4_CMD) {
    return prv_command();
  }

  mpsl_pbl_lock();
  ret = sdc_hci_data_put(s_tx);
  mpsl_pbl_unlock();

  if (ret != 0) {
    PBL_LOG_ERR("ACL of %u bytes rejected (%d)", (unsigned int)s_tx_len, (int)ret);
    return -ENOBUFS;
  }

  pbl_sem_give(&s_wake);

  return 0;
}

const struct pbl_bt_hci_ops pbl_bt_hci_nrf_sdc_ops = {
  .open = prv_open,
  .close = prv_close,
  .tx_begin = prv_tx_begin,
  .tx_write = prv_tx_write,
  .tx_end = prv_tx_end,
  .rx_resume = prv_rx_resume,
};

#include PBL_DT_INSTANCES(nordic_nrf54l15_radio)
