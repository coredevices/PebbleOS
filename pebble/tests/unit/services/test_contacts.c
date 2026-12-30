/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/fs/fs.h>
#include <pbl/util/size.h>

#include <pbl_test.h>
#include <pebble/services/blob_db/contacts_db.h>
#include <pebble/services/contacts/attributes_address.h>
#include <pebble/services/contacts/contacts.h>

// Fakes
////////////////////////////////////////////////////////////////
#include <fake_pfs.h>
#include <fake_rtc.h>
#include <fake_spi_flash.h>

// Stubs
////////////////////////////////////////////////////////////////

#define CONTACT_1_UUID \
  0x60, 0xcd, 0x45, 0x67, 0x2b, 0xcf, 0x45, 0xb3, 0x8d, 0x4c, 0x75, 0x34, 0xda, 0x6f, 0x16, 0xe3
#define ADDRESS_1_UUID \
  0xc2, 0x77, 0x31, 0x10, 0xcc, 0x01, 0x44, 0x4b, 0xaa, 0x46, 0xe0, 0xa8, 0xbe, 0xd6, 0x6e, 0x43

static const uint8_t s_contact_1[] = {
  // Uuid
  CONTACT_1_UUID,
  // Flags
  0x00,
  0x00,
  0x00,
  0x00,
  // Number of Attributes,
  0x01,
  // Number of Addresses,
  0x01,

  // Attribute 1
  0x01, // Attribute ID - Title
  0x08,
  0x00, // Attribute Length
  // Attribute text: "John Doe"
  'J',
  'o',
  'h',
  'n',
  ' ',
  'D',
  'o',
  'e',

  // Address 1
  // Uuid
  ADDRESS_1_UUID,
  0x01, // AddressType - PhoneNumber
  0x02, // Number of attributes
  // Address Attributes
  0x01, // Attribute ID - Title
  0x04,
  0x00, // Attribute Length
  // Attribute text:
  'h',
  'o',
  'm',
  'e',
  0x27, // Attribute ID - Address
  0x0a,
  0x00, // Attribute Length
  // Attribute text:
  '0',
  '1',
  '2',
  '3',
  '4',
  '5',
  '6',
  '7',
  '8',
  '9',
};

PBL_TEST_SETUP(contacts) {
  fake_spi_flash_init(0, 0x1000000);
  fake_pfs_mount();
  contacts_db_init();
}

PBL_TEST_TEARDOWN(contacts) {
}

static Attribute address1_attributes[] = {
  {.id = AttributeIdTitle, .cstring = "home"},
  {.id = AttributeIdAddress, .cstring = "0123456789"},
};

static Address addresses[] = {
  {.id = {ADDRESS_1_UUID},
   .type = AddressTypePhoneNumber,
   .attr_list = {
     .num_attributes = PBL_ARRAY_SIZE(address1_attributes), .attributes = address1_attributes
   }},
};

static Attribute attributes[] = {
  {.id = AttributeIdTitle, .cstring = "John Doe"},
};

static void prv_assert_attributes_equal(const AttributeList *list, const Attribute *expected,
                                        size_t num_expected) {
  pbl_test_assert_eq(list->num_attributes, num_expected);
  for (size_t i = 0; i < num_expected; i++) {
    pbl_test_assert_eq(list->attributes[i].id, expected[i].id);
    pbl_test_assert_str_eq(list->attributes[i].cstring, expected[i].cstring);
  }
}

PBL_TEST(contacts, get_contact_by_uuid) {
  const Uuid uuid = (Uuid){CONTACT_1_UUID};

  uint8_t serialized_contact[sizeof(s_contact_1)];
  memcpy(serialized_contact, s_contact_1, sizeof(s_contact_1));

  pbl_test_assert_eq(contacts_db_insert((uint8_t *)&uuid, UUID_SIZE, (uint8_t *)&serialized_contact,
                                        sizeof(serialized_contact)),
                     0);
  pbl_test_assert(contacts_db_get_len((uint8_t *)&uuid, UUID_SIZE) > 0);

  Contact *contact = contacts_get_contact_by_uuid(&uuid);
  pbl_test_assert(contact);
  pbl_test_assert_mem_eq(&contact->id, &uuid, UUID_SIZE);
  pbl_test_assert_eq(contact->flags, 0);
  prv_assert_attributes_equal(&contact->attr_list, attributes, PBL_ARRAY_SIZE(attributes));
  pbl_test_assert_eq(contact->addr_list.num_addresses, PBL_ARRAY_SIZE(addresses));
  for (size_t i = 0; i < PBL_ARRAY_SIZE(addresses); i++) {
    const Address *address = &contact->addr_list.addresses[i];
    pbl_test_assert_mem_eq(&address->id, &addresses[i].id, UUID_SIZE);
    pbl_test_assert_eq(address->type, addresses[i].type);
    prv_assert_attributes_equal(&address->attr_list, addresses[i].attr_list.attributes,
                                addresses[i].attr_list.num_attributes);
  }

  contacts_free_contact(contact);
}
