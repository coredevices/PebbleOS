/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <pbl/bluetooth/bas.h>
#include <pbl/bluetooth/bond.h>
#include <pbl/bluetooth/dis.h>
#include <pbl/bluetooth/gatts.h>
#include <pbl/bluetooth/pps.h>

#include <host/ble_hs.h>
#include <os/os_mbuf.h>
#include <pbl_test.h>

#define HANDLE_A    1
#define HANDLE_GONE 9

#define STATUS_ATTR_HANDLE 0x21

static const ble_addr_t s_bonded = {BLE_ADDR_PUBLIC, {1, 1, 1, 1, 1, 1}};
static const ble_addr_t s_other = {BLE_ADDR_PUBLIC, {2, 2, 2, 2, 2, 2}};

/* Single buffer packets */

struct fake_mbuf {
  struct os_mbuf om;
  struct os_mbuf_pkthdr hdr;
  uint8_t data[64];
};

static int s_num_mbufs;
static bool s_mbuf_alloc_fails;
static bool s_mbuf_append_fails;
static bool s_mbuf_to_flat_fails;

static struct os_mbuf *prv_mbuf(const void *data, uint16_t len) {
  struct fake_mbuf *m = calloc(1, sizeof(*m));

  pbl_test_assert(len <= sizeof(m->data));
  m->om.om_data = m->data;
  m->om.om_pkthdr_len = sizeof(m->hdr);
  m->om.om_len = len;
  m->hdr.omp_len = len;
  if (len != 0U) {
    memcpy(m->data, data, len);
  }
  s_num_mbufs++;
  return &m->om;
}

static void prv_mbuf_free(struct os_mbuf *om) {
  s_num_mbufs--;
  free(om);
}

struct os_mbuf *ble_hs_mbuf_from_flat(const void *buf, uint16_t len) {
  return s_mbuf_alloc_fails ? nullptr : prv_mbuf(buf, len);
}

int ble_hs_mbuf_to_flat(const struct os_mbuf *om, void *flat, uint16_t max_len,
                        uint16_t *out_copy_len) {
  uint16_t len = (om->om_len < max_len) ? om->om_len : max_len;

  if (s_mbuf_to_flat_fails) {
    return BLE_HS_EUNKNOWN;
  }
  memcpy(flat, om->om_data, len);
  if (out_copy_len != nullptr) {
    *out_copy_len = len;
  }
  /* As NimBLE's: a longer packet is truncated */
  return 0;
}

int os_mbuf_append(struct os_mbuf *om, const void *data, uint16_t len) {
  struct fake_mbuf *m = (struct fake_mbuf *)om;

  if (s_mbuf_append_fails) {
    return OS_ENOMEM;
  }
  pbl_test_assert(om->om_len + len <= sizeof(m->data));
  memcpy(&m->data[om->om_len], data, len);
  om->om_len += len;
  m->hdr.omp_len += len;
  return 0;
}

/* The GATT server */

static const struct ble_gatt_svc_def *s_added[4];
static int s_num_added;
static int s_count_cfg_rc;
static int s_add_svcs_rc;

int ble_gatts_count_cfg(const struct ble_gatt_svc_def *defs) {
  return s_count_cfg_rc;
}

int ble_gatts_add_svcs(const struct ble_gatt_svc_def *svcs) {
  if (s_add_svcs_rc != 0) {
    return s_add_svcs_rc;
  }
  pbl_test_assert(s_num_added < 4);
  s_added[s_num_added++] = svcs;
  return 0;
}

static int s_find_chr_rc;

int ble_gatts_find_chr(const ble_uuid_t *svc_uuid, const ble_uuid_t *chr_uuid,
                       uint16_t *out_def_handle, uint16_t *out_val_handle) {
  static const ble_uuid128_t status_uuid =
      PBL_BT_PPS_UUID128_INIT(PBL_BT_PPS_CONNECTION_STATUS_UUID_32BIT);

  pbl_test_assert_eq(BLE_UUID16(svc_uuid)->value, PBL_BT_PPS_UUID_16BIT);
  pbl_test_assert_mem_eq(BLE_UUID128(chr_uuid)->value, status_uuid.value, 16);
  *out_val_handle = STATUS_ATTR_HANDLE;
  return s_find_chr_rc;
}

static int s_num_notified;
static uint16_t s_notified_conn;
static uint16_t s_notified_attr;
static uint8_t s_notified[8];
static uint16_t s_notified_len;
static int s_notify_rc;

int ble_gatts_notify_custom(uint16_t conn_handle, uint16_t att_handle, struct os_mbuf *om) {
  s_num_notified++;
  s_notified_conn = conn_handle;
  s_notified_attr = att_handle;
  s_notified_len = om->om_len;
  memcpy(s_notified, om->om_data, om->om_len);
  prv_mbuf_free(om);
  return s_notify_rc;
}

/* GAP */

static ble_gap_event_fn *s_listener_fn;
static int s_listener_rc;

int ble_gap_event_listener_register(struct ble_gap_event_listener *listener, ble_gap_event_fn *fn,
                                    void *arg) {
  if (s_listener_rc != 0) {
    return s_listener_rc;
  }
  if (s_listener_fn != nullptr) {
    return BLE_HS_EALREADY;
  }
  s_listener_fn = fn;
  return 0;
}

static bool s_encrypted;
static uint8_t s_role = BLE_GAP_ROLE_SLAVE;
static const ble_addr_t *s_peer = &s_bonded;

int ble_gap_conn_find(uint16_t handle, struct ble_gap_conn_desc *out_desc) {
  if (handle != HANDLE_A) {
    return BLE_HS_ENOTCONN;
  }
  memset(out_desc, 0, sizeof(*out_desc));
  out_desc->conn_handle = handle;
  out_desc->peer_id_addr = *s_peer;
  out_desc->sec_state.encrypted = s_encrypted;
  out_desc->role = s_role;
  return 0;
}

static int s_num_security;
static int s_security_rc;

int ble_gap_security_initiate(uint16_t conn_handle) {
  pbl_test_assert_eq(conn_handle, HANDLE_A);
  s_num_security++;
  return s_security_rc;
}

/* The bonds */

static size_t s_bond_count;

int pbl_bt_bond_get(const ble_addr_t *addr, struct pbl_bt_bond_info *info) {
  return (s_bond_count > 0U && ble_addr_cmp(addr, &s_bonded) == 0) ? 0 : -ENOENT;
}

size_t pbl_bt_bond_count(void) {
  return s_bond_count;
}

/* The DIS and BAS of NimBLE */

static int s_num_dis_inits;
static const char *s_dis_model;
static const char *s_dis_serial;
static const char *s_dis_fw;
static const char *s_dis_sw;
static const char *s_dis_manufacturer;

void ble_svc_dis_init(void) {
  s_num_dis_inits++;
}

int ble_svc_dis_model_number_set(const char *value) {
  s_dis_model = value;
  return 0;
}

int ble_svc_dis_serial_number_set(const char *value) {
  s_dis_serial = value;
  return 0;
}

int ble_svc_dis_firmware_revision_set(const char *value) {
  s_dis_fw = value;
  return 0;
}

int ble_svc_dis_software_revision_set(const char *value) {
  s_dis_sw = value;
  return 0;
}

int ble_svc_dis_manufacturer_name_set(const char *value) {
  s_dis_manufacturer = value;
  return 0;
}

static int s_num_bas_inits;
static int s_bas_level = -1;

void ble_svc_bas_init(void) {
  s_num_bas_inits++;
}

int ble_svc_bas_battery_level_set(uint8_t level) {
  s_bas_level = level;
  return 0;
}

static void prv_reset(void) {
  s_num_mbufs = 0;
  s_mbuf_alloc_fails = false;
  s_mbuf_append_fails = false;
  s_mbuf_to_flat_fails = false;
  s_num_added = 0;
  s_count_cfg_rc = 0;
  s_add_svcs_rc = 0;
  s_find_chr_rc = 0;
  s_num_notified = 0;
  s_notify_rc = 0;
  s_listener_rc = 0;
  s_encrypted = false;
  s_role = BLE_GAP_ROLE_SLAVE;
  s_peer = &s_bonded;
  s_num_security = 0;
  s_security_rc = 0;
  s_bond_count = 0U;
  s_num_dis_inits = 0;
  s_dis_model = nullptr;
  s_num_bas_inits = 0;
  s_bas_level = -1;
}

/* ---- the GATT server ---- */

static const struct ble_gatt_svc_def s_svcs[] = {
  {.type = BLE_GATT_SVC_TYPE_PRIMARY, .uuid = BLE_UUID16_DECLARE(0x1234)},
  {0},
};

PBL_TEST_SETUP(bt_gatts) {
  prv_reset();
}

PBL_TEST_TEARDOWN(bt_gatts) {
  pbl_test_assert_eq(s_num_mbufs, 0);
}

PBL_TEST(bt_gatts, add) {
  pbl_test_assert_eq(pbl_bt_gatts_add(s_svcs), 0);
  pbl_test_assert_eq(s_num_added, 1);
  pbl_test_assert_ptr_eq(s_added[0], s_svcs);
}

PBL_TEST(bt_gatts, add_errors) {
  s_count_cfg_rc = BLE_HS_EINVAL;
  pbl_test_assert_eq(pbl_bt_gatts_add(s_svcs), -EINVAL);

  s_count_cfg_rc = 0;
  s_add_svcs_rc = BLE_HS_ENOMEM;
  pbl_test_assert_eq(pbl_bt_gatts_add(s_svcs), -ENOMEM);

  s_add_svcs_rc = BLE_HS_EBUSY;
  pbl_test_assert_eq(pbl_bt_gatts_add(s_svcs), -EIO);
  pbl_test_assert_eq(s_num_added, 0);
}

PBL_TEST(bt_gatts, add_services_adds_every_service) {
  pbl_test_assert_eq(pbl_bt_gatts_add_services(), 0);
  /* The pairing service */
  pbl_test_assert_eq(s_num_added, 1);
  pbl_test_assert_eq(BLE_UUID16(s_added[0]->uuid)->value, PBL_BT_PPS_UUID_16BIT);
  pbl_test_assert_eq(s_num_dis_inits, 1);
  pbl_test_assert_eq(s_num_bas_inits, 1);
}

PBL_TEST(bt_gatts, add_services_stops_at_a_failure) {
  s_count_cfg_rc = BLE_HS_EINVAL;
  pbl_test_assert_eq(pbl_bt_gatts_add_services(), -EINVAL);
  pbl_test_assert_eq(s_num_added, 0);
}

PBL_TEST(bt_gatts, notify) {
  static const uint8_t data[] = {1, 2, 3};

  pbl_test_assert_eq(pbl_bt_gatts_notify(HANDLE_A, 7, data, sizeof(data)), 0);
  pbl_test_assert_eq(s_num_notified, 1);
  pbl_test_assert_eq(s_notified_conn, HANDLE_A);
  pbl_test_assert_eq(s_notified_attr, 7);
  pbl_test_assert_eq(s_notified_len, sizeof(data));
  pbl_test_assert_mem_eq(s_notified, data, sizeof(data));
}

PBL_TEST(bt_gatts, notify_errors) {
  static const uint8_t data[] = {1};

  s_mbuf_alloc_fails = true;
  pbl_test_assert_eq(pbl_bt_gatts_notify(HANDLE_A, 7, data, sizeof(data)), -ENOMEM);
  pbl_test_assert_eq(s_num_notified, 0);
  s_mbuf_alloc_fails = false;

  s_notify_rc = BLE_HS_ENOMEM;
  pbl_test_assert_eq(pbl_bt_gatts_notify(HANDLE_A, 7, data, sizeof(data)), -ENOMEM);
  s_notify_rc = BLE_HS_ENOTCONN;
  pbl_test_assert_eq(pbl_bt_gatts_notify(HANDLE_A, 7, data, sizeof(data)), -ENOTCONN);
  s_notify_rc = BLE_HS_EUNKNOWN;
  pbl_test_assert_eq(pbl_bt_gatts_notify(HANDLE_A, 7, data, sizeof(data)), -EIO);
  pbl_test_assert_eq(s_num_notified, 3);
}

/* ---- the pairing service ---- */

static ble_gatt_access_fn *s_status_cb;
static ble_gatt_access_fn *s_trigger_cb;

static void prv_add_pps(void) {
  const struct ble_gatt_chr_def *chrs;

  pbl_test_assert_eq(pbl_bt_gatts_add_services(), 0);
  pbl_test_assert_eq(s_num_added, 1);
  chrs = s_added[0]->characteristics;
  pbl_test_assert_eq(chrs[0].flags, BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_NOTIFY);
  pbl_test_assert_eq(chrs[1].flags, BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE);
  pbl_test_assert(chrs[2].uuid == nullptr);
  s_status_cb = chrs[0].access_cb;
  s_trigger_cb = chrs[1].access_cb;
}

static int prv_access(ble_gatt_access_fn *cb, uint16_t conn_handle, uint8_t op, const void *data,
                      uint16_t len, uint8_t *out) {
  struct ble_gatt_access_ctxt ctxt = {.op = op, .om = prv_mbuf(data, len)};
  int rc = cb(conn_handle, 0x20, &ctxt, nullptr);

  if (out != nullptr) {
    memcpy(out, ctxt.om->om_data, ctxt.om->om_len);
  }
  prv_mbuf_free(ctxt.om);
  return rc;
}

static uint8_t prv_read_status(void) {
  uint8_t status[PBL_BT_PPS_CONNECTIVITY_STATUS_SIZE] = {0xff, 0xff, 0xff, 0xff};

  pbl_test_assert_eq(
      prv_access(s_status_cb, HANDLE_A, BLE_GATT_ACCESS_OP_READ_CHR, nullptr, 0, status), 0);
  pbl_test_assert_eq(status[1], 0);
  pbl_test_assert_eq(status[2], 0);
  pbl_test_assert_eq(status[3], 0);
  return status[0];
}

static int prv_write_trigger(uint8_t flags) {
  return prv_access(s_trigger_cb, HANDLE_A, BLE_GATT_ACCESS_OP_WRITE_CHR, &flags, 1, nullptr);
}

static int prv_gap_event(struct ble_gap_event *event) {
  pbl_test_assert(s_listener_fn != nullptr);
  return s_listener_fn(event, nullptr);
}

PBL_TEST_SETUP(bt_pps) {
  prv_reset();
  prv_add_pps();
}

PBL_TEST_TEARDOWN(bt_pps) {
  pbl_test_assert_eq(s_num_mbufs, 0);
}

PBL_TEST(bt_pps, status) {
  const uint8_t base =
      PBL_BT_PPS_STATUS_CONNECTED | PBL_BT_PPS_STATUS_NO_SECURITY_REQUEST_SUPPORTED;

  pbl_test_assert_eq(prv_read_status(), base);

  s_bond_count = 1U;
  pbl_test_assert_eq(prv_read_status(),
                     base | PBL_BT_PPS_STATUS_BONDED | PBL_BT_PPS_STATUS_HAS_BONDED_GATEWAY);

  s_encrypted = true;
  s_peer = &s_other;
  pbl_test_assert_eq(prv_read_status(),
                     base | PBL_BT_PPS_STATUS_ENCRYPTED | PBL_BT_PPS_STATUS_HAS_BONDED_GATEWAY);
}

PBL_TEST(bt_pps, status_errors) {
  pbl_test_assert_eq(
      prv_access(s_status_cb, HANDLE_GONE, BLE_GATT_ACCESS_OP_READ_CHR, nullptr, 0, nullptr),
      BLE_ATT_ERR_UNLIKELY);
  pbl_test_assert_eq(
      prv_access(s_status_cb, HANDLE_A, BLE_GATT_ACCESS_OP_WRITE_CHR, "x", 1, nullptr),
      BLE_ATT_ERR_UNLIKELY);

  s_mbuf_append_fails = true;
  pbl_test_assert_eq(
      prv_access(s_status_cb, HANDLE_A, BLE_GATT_ACCESS_OP_READ_CHR, nullptr, 0, nullptr),
      BLE_ATT_ERR_INSUFFICIENT_RES);
}

PBL_TEST(bt_pps, trigger_read_asks_for_security) {
  pbl_test_assert_eq(
      prv_access(s_trigger_cb, HANDLE_A, BLE_GATT_ACCESS_OP_READ_CHR, nullptr, 0, nullptr), 0);
  pbl_test_assert_eq(s_num_security, 1);

  /* Not once encrypted */
  s_encrypted = true;
  pbl_test_assert_eq(
      prv_access(s_trigger_cb, HANDLE_A, BLE_GATT_ACCESS_OP_READ_CHR, nullptr, 0, nullptr), 0);
  pbl_test_assert_eq(s_num_security, 1);
}

PBL_TEST(bt_pps, trigger_security_errors) {
  /* A pairing that runs already is fine */
  s_security_rc = BLE_HS_EALREADY;
  pbl_test_assert_eq(prv_write_trigger(0), 0);

  s_security_rc = BLE_HS_ENOTCONN;
  pbl_test_assert_eq(prv_write_trigger(0), BLE_ATT_ERR_UNLIKELY);
  pbl_test_assert_eq(s_num_security, 2);
}

PBL_TEST(bt_pps, trigger_write_flags) {
  /* Unencrypted: security unless told not to */
  pbl_test_assert_eq(prv_write_trigger(0), 0);
  pbl_test_assert_eq(s_num_security, 1);
  pbl_test_assert_eq(prv_write_trigger(PBL_BT_PPS_TRIGGER_NO_SECURITY_REQUEST), 0);
  pbl_test_assert_eq(s_num_security, 1);

  /* Encrypted: only when forced */
  s_encrypted = true;
  pbl_test_assert_eq(prv_write_trigger(0), 0);
  pbl_test_assert_eq(s_num_security, 1);
  pbl_test_assert_eq(prv_write_trigger(PBL_BT_PPS_TRIGGER_FORCE_SECURITY_REQUEST), 0);
  pbl_test_assert_eq(s_num_security, 2);
  pbl_test_assert_eq(prv_write_trigger(PBL_BT_PPS_TRIGGER_FORCE_SECURITY_REQUEST |
                                       PBL_BT_PPS_TRIGGER_NO_SECURITY_REQUEST),
                     0);
  pbl_test_assert_eq(s_num_security, 3);

  /* Only the first byte counts */
  const uint8_t two[] = {PBL_BT_PPS_TRIGGER_FORCE_SECURITY_REQUEST, 0};
  pbl_test_assert_eq(
      prv_access(s_trigger_cb, HANDLE_A, BLE_GATT_ACCESS_OP_WRITE_CHR, two, 2, nullptr), 0);
  pbl_test_assert_eq(s_num_security, 4);
}

PBL_TEST(bt_pps, central_connection_cannot_trigger) {
  /* An accessory the device connected to */
  s_role = BLE_GAP_ROLE_MASTER;
  pbl_test_assert_eq(
      prv_access(s_trigger_cb, HANDLE_A, BLE_GATT_ACCESS_OP_READ_CHR, nullptr, 0, nullptr),
      BLE_ATT_ERR_INSUFFICIENT_AUTHOR);
  pbl_test_assert_eq(prv_write_trigger(PBL_BT_PPS_TRIGGER_FORCE_SECURITY_REQUEST),
                     BLE_ATT_ERR_INSUFFICIENT_AUTHOR);
  pbl_test_assert_eq(s_num_security, 0);
}

PBL_TEST(bt_pps, trigger_errors) {
  pbl_test_assert_eq(
      prv_access(s_trigger_cb, HANDLE_GONE, BLE_GATT_ACCESS_OP_READ_CHR, nullptr, 0, nullptr),
      BLE_ATT_ERR_UNLIKELY);
  pbl_test_assert_eq(
      prv_access(s_trigger_cb, HANDLE_A, BLE_GATT_ACCESS_OP_READ_DSC, nullptr, 0, nullptr),
      BLE_ATT_ERR_UNLIKELY);
  pbl_test_assert_eq(
      prv_access(s_trigger_cb, HANDLE_A, BLE_GATT_ACCESS_OP_WRITE_CHR, nullptr, 0, nullptr),
      BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN);

  s_mbuf_to_flat_fails = true;
  pbl_test_assert_eq(prv_write_trigger(0), BLE_ATT_ERR_UNLIKELY);
  pbl_test_assert_eq(s_num_security, 0);
}

PBL_TEST(bt_pps, encryption_notifies_the_status) {
  struct ble_gap_event event = {
    .type = BLE_GAP_EVENT_ENC_CHANGE,
    .enc_change = {.conn_handle = HANDLE_A, .status = 0},
  };

  s_encrypted = true;
  s_bond_count = 1U;
  pbl_test_assert_eq(prv_gap_event(&event), 0);
  pbl_test_assert_eq(s_num_notified, 1);
  pbl_test_assert_eq(s_notified_conn, HANDLE_A);
  pbl_test_assert_eq(s_notified_attr, STATUS_ATTR_HANDLE);
  pbl_test_assert_eq(s_notified_len, PBL_BT_PPS_CONNECTIVITY_STATUS_SIZE);
  pbl_test_assert_eq(s_notified[0], PBL_BT_PPS_STATUS_CONNECTED |
                                        PBL_BT_PPS_STATUS_NO_SECURITY_REQUEST_SUPPORTED |
                                        PBL_BT_PPS_STATUS_BONDED | PBL_BT_PPS_STATUS_ENCRYPTED |
                                        PBL_BT_PPS_STATUS_HAS_BONDED_GATEWAY);

  /* A failed notification is only logged */
  s_notify_rc = BLE_HS_ENOMEM;
  pbl_test_assert_eq(prv_gap_event(&event), 0);
  pbl_test_assert_eq(s_num_notified, 2);
}

PBL_TEST(bt_pps, no_notification) {
  struct ble_gap_event event = {
    .type = BLE_GAP_EVENT_ENC_CHANGE,
    .enc_change = {.conn_handle = HANDLE_A, .status = BLE_HS_ETIMEOUT},
  };

  /* Encryption failed */
  pbl_test_assert_eq(prv_gap_event(&event), 0);

  /* Not an encryption change */
  event.type = BLE_GAP_EVENT_MTU;
  pbl_test_assert_eq(prv_gap_event(&event), 0);

  /* The connection is gone */
  event = (struct ble_gap_event){
    .type = BLE_GAP_EVENT_ENC_CHANGE,
    .enc_change = {.conn_handle = HANDLE_GONE}
  };
  pbl_test_assert_eq(prv_gap_event(&event), 0);

  /* An accessory the device connected to */
  event.enc_change.conn_handle = HANDLE_A;
  s_encrypted = true;
  s_role = BLE_GAP_ROLE_MASTER;
  pbl_test_assert_eq(prv_gap_event(&event), 0);
  s_role = BLE_GAP_ROLE_SLAVE;

  /* No such characteristic */
  s_find_chr_rc = BLE_HS_ENOENT;
  event.enc_change.conn_handle = HANDLE_A;
  pbl_test_assert_eq(prv_gap_event(&event), 0);

  pbl_test_assert_eq(s_num_notified, 0);
}

PBL_TEST(bt_pps, listener_failure_fails_the_add) {
  s_num_added = 0;
  s_listener_rc = BLE_HS_EINVAL;
  pbl_test_assert_eq(pbl_bt_gatts_add_services(), -EIO);
}

/* ---- the device information and battery services ---- */

PBL_TEST_SETUP(bt_dis_bas) {
  prv_reset();
}

PBL_TEST(bt_dis_bas, dis_without_info) {
  pbl_bt_dis_set_info(nullptr);
  pbl_test_assert_eq(pbl_bt_gatts_add_services(), 0);
  pbl_test_assert_eq(s_num_dis_inits, 1);
  pbl_test_assert(s_dis_model == nullptr);
}

PBL_TEST(bt_dis_bas, dis_with_info) {
  static const struct pbl_bt_dis_info info = {
    .model_number = "model",
    .manufacturer = "maker",
    .serial_number = "serial",
    .fw_revision = "v1.2.3",
    .sw_revision = "sw",
  };

  pbl_bt_dis_set_info(&info);
  pbl_test_assert_eq(pbl_bt_gatts_add_services(), 0);
  pbl_test_assert_eq(s_num_dis_inits, 1);
  pbl_test_assert_str_eq(s_dis_model, "model");
  pbl_test_assert_str_eq(s_dis_manufacturer, "maker");
  pbl_test_assert_str_eq(s_dis_serial, "serial");
  pbl_test_assert_str_eq(s_dis_fw, "v1.2.3");
  pbl_test_assert_str_eq(s_dis_sw, "sw");
  pbl_bt_dis_set_info(nullptr);
}

PBL_TEST(bt_dis_bas, bas) {
  pbl_test_assert_eq(pbl_bt_gatts_add_services(), 0);
  pbl_test_assert_eq(s_num_bas_inits, 1);

  pbl_bt_bas_handle_update(87);
  pbl_test_assert_eq(s_bas_level, 87);
}
