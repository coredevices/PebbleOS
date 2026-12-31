/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/assert.h>
#include <pbl/kernel/malloc.h>
#include <pbl/logging/logging.h>
#include <pbl/util/byteorder.h>
#include <pbl/util/math.h>

#include <pebble/services/timeline/attribute.h>
#include <pebble/services/timeline/attribute_private.h>

PBL_LOG_MODULE_DECLARE(service_timeline, CONFIG_SERVICE_TIMELINE_LOG_LEVEL);

#define MAX_LENGTH_TITLE            (64)
#define MAX_LENGTH_SUBTITLE         (64)
#define MAX_LENGTH_BODY             (512)
#define MAX_LENGTH_CANNED_RESPONSES (512)

static const uint16_t MAX_ATTRIBUTE_LENGTHS[] = {
  MAX_LENGTH_TITLE, MAX_LENGTH_SUBTITLE, MAX_LENGTH_BODY
};

// Times are split around the id so that every attribute of an item stays this small
_Static_assert(sizeof(Attribute) <= 2 * sizeof(void *), "Attribute grew");

typedef enum {
  AttributeTypeUnknown,
  AttributeTypeUuid,
  AttributeTypeString,
  AttributeTypeUint8,
  AttributeTypeUint16,
  AttributeTypeUint32,
  AttributeTypeInt8,
  AttributeTypeInt16,
  AttributeTypeInt32,
  AttributeTypeStringList,
  AttributeTypeResourceId,
  AttributeTypeUint32List,
  //! A time: 4 bytes serialized while it fits in 32 unsigned bits, 8 bytes beyond
  AttributeTypeTime,
} AttributeType;

static AttributeType prv_attribute_type(AttributeId id) {
  switch (id) {
    case AttributeIdChatId:
      return AttributeTypeUuid;
    case AttributeIdTitle:
    case AttributeIdSubtitle:
    case AttributeIdBody:
    case AttributeIdShortTitle:
    case AttributeIdShortSubtitle:
    case AttributeIdLocationName:
    case AttributeIdSender:
    case AttributeIdRankAway:
    case AttributeIdRankHome:
    case AttributeIdNameAway:
    case AttributeIdNameHome:
    case AttributeIdRecordAway:
    case AttributeIdRecordHome:
    case AttributeIdScoreAway:
    case AttributeIdScoreHome:
    case AttributeIdBroadcaster:
    case AttributeIdAppName:
    case AttributeIdiOSAppIdentifier:
    case AttributeIdAddress:
    case AttributeIdAuthCode:
    case AttributeIdSubtitleTemplateString:
      return AttributeTypeString;
    case AttributeIdAncsAction:
    case AttributeIdSportsGameState:
    case AttributeIdPrimaryColor:
    case AttributeIdSecondaryColor:
    case AttributeIdBgColor:
    case AttributeIdDisplayRecurring:
    case AttributeIdEmojiSupported:
    case AttributeIdHealthInsightType:
    case AttributeIdDisplayTime:
    case AttributeIdMuteDayOfWeek:
    case AttributeIdHealthActivityType:
    case AttributeIdAlarmKind:
    case AttributeIdImageAspectRatio:
    case AttributeIdWeatherPinKind:
      return AttributeTypeUint8;
    case AttributeIdIconTiny:
    case AttributeIdIconSmall:
    case AttributeIdIconLarge:
    case AttributeIdIconPin:
    case AttributeIdIcon:
      return AttributeTypeResourceId;
    case AttributeIdLaunchCode:
    case AttributeIdAncsId:
      return AttributeTypeUint32;
    case AttributeIdLastUpdated:
    case AttributeIdTimestamp:
    case AttributeIdMuteExpiration:
      return AttributeTypeTime;
    case AttributeIdCannedResponses:
    case AttributeIdHeadings:
    case AttributeIdParagraphs:
    case AttributeIdMetricNames:
    case AttributeIdMetricValues:
    case AttributeIdNotificationFilteringRules:
      return AttributeTypeStringList;
    case AttributeIdMetricIcons:
    case AttributeIdVibrationPattern:
      return AttributeTypeUint32List;
    default:
      return AttributeTypeUnknown;
  }
}

static bool prv_deserialize_attribute(char **buffer, char *const buf_end, const uint8_t **cursor,
                                      const uint8_t *payload_end, Attribute *notif_attr) {
  SerializedAttributeHeader *attribute = (SerializedAttributeHeader *)*cursor;

  *cursor += sizeof(SerializedAttributeHeader);

  notif_attr->id = attribute->id;
  switch (prv_attribute_type(attribute->id)) {
    case AttributeTypeUuid:
      if (attribute->length != 16 || buf_end - *buffer < 16)
        return false;
      notif_attr->uuid = (uint8_t *)*buffer;
      memcpy(*buffer, *cursor, 16);
      *buffer += 16;
      break;
    case AttributeTypeString: {
      notif_attr->cstring = *buffer;
      uint16_t attr_length;
      if (attribute->id <= AttributeIdBody) {
        // Valid attribute IDs start at 1 but MAX_ATTRIBUTE_LENGTHS indexes starts at 0, so -1
        attr_length = PBL_MIN(MAX_ATTRIBUTE_LENGTHS[attribute->id - 1], attribute->length);
      } else if (attribute->id == AttributeIdSubtitleTemplateString) {
        attr_length = PBL_MIN((uint16_t)ATTRIBUTE_APP_GLANCE_SUBTITLE_MAX_LEN, attribute->length);
      } else {
        attr_length = attribute->length;
      }
      *buffer += attr_length + 1;
      PBL_ASSERTN(*buffer <= buf_end);
      memcpy(notif_attr->cstring, *cursor, attr_length);
      notif_attr->cstring[attr_length] = '\0';
      break;
    }
    case AttributeTypeUint8:
      if (attribute->length != sizeof(uint8_t)) {
        return false;
      }
      notif_attr->uint8 = **cursor;
      break;
    case AttributeTypeUint32:
      if (attribute->length != sizeof(uint32_t)) {
        return false;
      }
      notif_attr->uint32 = *(uint32_t *)*cursor;
      break;
    case AttributeTypeTime:
      if (attribute->length == sizeof(uint32_t)) {
        attribute_set_time(notif_attr, pbl_get_le32(*cursor));
      } else if (attribute->length == sizeof(int64_t)) {
        attribute_set_time(notif_attr, (int64_t)pbl_get_le64(*cursor));
      } else {
        return false;
      }
      break;
    case AttributeTypeResourceId:
      if (attribute->length != sizeof(uint32_t)) {
        return false;
      }
      notif_attr->uint32 = *(uint32_t *)*cursor;
      break;
    case AttributeTypeStringList: {
      notif_attr->string_list = (struct pbl_string_list *)*buffer;
      notif_attr->string_list->serialized_byte_length =
          PBL_MIN((uint16_t)MAX_LENGTH_CANNED_RESPONSES, attribute->length);
      uint16_t data_length = notif_attr->string_list->serialized_byte_length +
                             (uint16_t)sizeof(char); // terminator after last string
      *buffer += sizeof(struct pbl_string_list) + data_length;
      PBL_ASSERTN(*buffer <= buf_end);
      memcpy(notif_attr->string_list->data, *cursor, data_length - 1);
      notif_attr->string_list->data[data_length - 1] = '\0';
      break;
    }
    case AttributeTypeUint32List: {
      notif_attr->uint32_list = (Uint32List *)*buffer;
      *buffer += attribute->length;
      PBL_ASSERTN(*buffer <= buf_end);
      memcpy(notif_attr->uint32_list, *cursor, attribute->length);
      break;
    }

    default:
      return false;
      break;
  }
  *cursor += attribute->length;
  return true;
}

static bool prv_serialized_attribute_fits(const uint8_t *cursor, const uint8_t *end) {
  if ((cursor + sizeof(SerializedAttributeHeader)) > end) {
    return false;
  }
  const SerializedAttributeHeader *attribute = (const SerializedAttributeHeader *)cursor;
  return (cursor + sizeof(SerializedAttributeHeader) + attribute->length) <= end;
}

static int32_t prv_get_buffer_size_for_serialized_attribute(const uint8_t **cursor,
                                                            const uint8_t *end) {
  if (!prv_serialized_attribute_fits(*cursor, end)) {
    return -1;
  }
  SerializedAttributeHeader *attribute = (SerializedAttributeHeader *)*cursor;
  *cursor += sizeof(SerializedAttributeHeader);
  int32_t string_alloc_size = 0;
  switch (prv_attribute_type(attribute->id)) {
    case AttributeTypeString:
      if (attribute->id <= AttributeIdBody) {
        string_alloc_size +=
            PBL_MIN(MAX_ATTRIBUTE_LENGTHS[attribute->id - 1], attribute->length) + 1;
      } else if (attribute->id == AttributeIdSubtitleTemplateString) {
        string_alloc_size += PBL_MIN(ATTRIBUTE_APP_GLANCE_SUBTITLE_MAX_LEN, attribute->length) + 1;
      } else {
        string_alloc_size += attribute->length + 1;
      }
      break;
    case AttributeTypeStringList:
      string_alloc_size += sizeof(struct pbl_string_list) +
                           PBL_MIN(MAX_LENGTH_CANNED_RESPONSES, attribute->length) + 1;
      break;
    case AttributeTypeUuid:
    case AttributeTypeUint32List:
      string_alloc_size += attribute->length;
      break;
    default:
      // Attribute will be stored in place, not in string buffer
      break;
  }
  *cursor += attribute->length;
  return string_alloc_size;
}

Attribute *prv_add_attribute(AttributeList *list, AttributeId id) {
  Attribute *attribute_found = attribute_find(list, id);
  if (attribute_found) {
    return attribute_found;
  }

  uint8_t attribute_idx = list->num_attributes;
  list->num_attributes++;
  list->attributes = pbl_realloc(list->attributes, list->num_attributes * sizeof(Attribute));
  // Zeroed, so a value set through a narrower member reads the same through a wider one
  list->attributes[attribute_idx] = (Attribute){.id = id};
  return &list->attributes[attribute_idx];
}

bool attribute_list_narrow_serialized_times(const uint8_t **src, const uint8_t *src_end,
                                            uint8_t **dst, uint8_t num_attributes) {
  for (int i = 0; i < num_attributes; i++) {
    SerializedAttributeHeader hdr;
    if (*src + sizeof(hdr) > src_end) {
      return false;
    }
    memcpy(&hdr, *src, sizeof(hdr));
    const uint8_t *val = *src + sizeof(hdr);
    if (val + hdr.length > src_end) {
      return false;
    }
    *src = val + hdr.length;
    if (prv_attribute_type(hdr.id) == AttributeTypeTime && hdr.length == sizeof(int64_t)) {
      const int64_t time = (int64_t)pbl_get_le64(val);
      const uint32_t time32 = (time < 0) ? 0 : (uint32_t)PBL_MIN(time, (int64_t)UINT32_MAX);
      hdr.length = sizeof(time32);
      memcpy(*dst, &hdr, sizeof(hdr));
      pbl_put_le32(time32, *dst + sizeof(hdr));
    } else {
      memmove(*dst, val - sizeof(hdr), sizeof(hdr) + hdr.length);
    }
    *dst += sizeof(hdr) + hdr.length;
  }
  return true;
}

int32_t attribute_get_buffer_size_for_serialized_attributes(uint8_t num_attributes,
                                                            const uint8_t **cursor,
                                                            const uint8_t *end) {
  int32_t size = 0;
  for (unsigned int i = 0; i < num_attributes; i++) {
    int32_t result = prv_get_buffer_size_for_serialized_attribute(cursor, end);
    if (result < 0) {
      return result;
    }
    size += result;
  }
  return size;
}

// Times that fit in 32 unsigned bits stay 4 bytes, as phones and earlier firmware expect.
static size_t prv_time_serialized_size(time_t time) {
  return (time >= 0 && time <= (time_t)UINT32_MAX) ? sizeof(uint32_t) : sizeof(int64_t);
}

size_t attribute_list_get_serialized_size(const AttributeList *attr_list) {
  if (!attr_list) {
    return 0;
  }

  size_t size = 0;
  size += (attr_list->num_attributes * sizeof(SerializedAttributeHeader));
  for (int i = 0; i < attr_list->num_attributes; i++) {
    switch (prv_attribute_type(attr_list->attributes[i].id)) {
      case AttributeTypeUuid:
        size += 16;
        break;
      case AttributeTypeString:
        size += strlen(attr_list->attributes[i].cstring);
        break;
      case AttributeTypeResourceId:
      case AttributeTypeUint32:
        size += sizeof(attr_list->attributes[i].uint32);
        break;
      case AttributeTypeUint8:
        size += sizeof(attr_list->attributes[i].uint8);
        break;
      case AttributeTypeStringList:
        size += attr_list->attributes[i].string_list->serialized_byte_length;
        break;
      case AttributeTypeUint32List:
        size += Uint32ListSize(attr_list->attributes[i].uint32_list->num_values);
        break;
      case AttributeTypeTime:
        size += prv_time_serialized_size(attribute_time(&attr_list->attributes[i]));
        break;
      default:
        break;
    }
  }
  return size;
}

size_t attribute_list_serialize(const AttributeList *attr_list, uint8_t *buffer, uint8_t *buf_end) {
  PBL_ASSERTN(attr_list != nullptr);
  PBL_ASSERTN(buffer != nullptr);
  PBL_ASSERTN(buf_end != nullptr);

  uint8_t *buf_start = buffer;

  for (int i = 0; i < attr_list->num_attributes; i++) {
    SerializedAttributeHeader *attribute = (SerializedAttributeHeader *)buffer;
    buffer += sizeof(SerializedAttributeHeader);
    PBL_ASSERTN(buffer <= buf_end);
    attribute->id = attr_list->attributes[i].id;
    switch (prv_attribute_type(attr_list->attributes[i].id)) {
      case AttributeTypeUuid:
        attribute->length = 16;
        memcpy(buffer, attr_list->attributes[i].uuid, 16);
        break;
      case AttributeTypeString:
        attribute->length = strlen(attr_list->attributes[i].cstring);
        memcpy(buffer, attr_list->attributes[i].cstring, attribute->length);
        break;
      case AttributeTypeUint32:
      case AttributeTypeResourceId:
        attribute->length = sizeof(uint32_t);
        memcpy(buffer, &attr_list->attributes[i].uint32, attribute->length);
        break;
      case AttributeTypeUint8:
        attribute->length = sizeof(uint8_t);
        memcpy(buffer, &attr_list->attributes[i].uint8, attribute->length);
        break;

      case AttributeTypeStringList:
        attribute->length = attr_list->attributes[i].string_list->serialized_byte_length;
        memcpy(buffer, attr_list->attributes[i].string_list->data, attribute->length);
        break;
      case AttributeTypeUint32List:
        attribute->length = Uint32ListSize(attr_list->attributes[i].uint32_list->num_values);
        memcpy(buffer, attr_list->attributes[i].uint32_list, attribute->length);
        break;
      case AttributeTypeTime: {
        const time_t time = attribute_time(&attr_list->attributes[i]);
        attribute->length = prv_time_serialized_size(time);
        if (attribute->length == sizeof(uint32_t)) {
          pbl_put_le32((uint32_t)time, buffer);
        } else {
          pbl_put_le64((uint64_t)(int64_t)time, buffer);
        }
        break;
      }
      default:
        attribute->length = 0;
        break;
    }
    buffer += attribute->length;
    PBL_ASSERTN(buffer <= buf_end);
  }
  return buffer - buf_start;
}

bool attribute_deserialize_list(char **buffer, char *const buf_end, const uint8_t **cursor,
                                const uint8_t *payload_end, AttributeList *attr_list) {
  uint8_t num_deserialized = 0;
  for (int i = 0; i < attr_list->num_attributes; i++) {
    if (!prv_serialized_attribute_fits(*cursor, payload_end)) {
      return false;
    }
    const SerializedAttributeHeader *attribute = (const SerializedAttributeHeader *)*cursor;
    if (prv_attribute_type(attribute->id) == AttributeTypeUnknown) {
      PBL_LOG_DBG("Skipping unknown attribute %u", attribute->id);
      *cursor += sizeof(SerializedAttributeHeader) + attribute->length;
      continue;
    }
    if (!prv_deserialize_attribute(buffer, buf_end, cursor, payload_end,
                                   &attr_list->attributes[num_deserialized])) {
      return false;
    }
    num_deserialized++;
  }
  attr_list->num_attributes = num_deserialized;
  return true;
}

static size_t prv_get_attribute_length(const Attribute *attr) {
  switch (prv_attribute_type(attr->id)) {
    case AttributeTypeUuid:
      return 16;
    case AttributeTypeString:
      return strlen(attr->cstring) + 1; // +1 for null char
    case AttributeTypeStringList:
      return sizeof(struct pbl_string_list) + attr->string_list->serialized_byte_length +
             1; // +1 for null char
    case AttributeTypeUint32List:
      return Uint32ListSize(attr->uint32_list->num_values);
    default:
      // The rest of the types fit within the Attribute struct
      return 0;
  }
}

static bool prv_deep_copy_attribute(Attribute *dest, const Attribute *src, uint8_t **buffer,
                                    uint8_t *const buffer_end) {
  const size_t attribute_length = prv_get_attribute_length(src);
  if (*buffer + attribute_length > buffer_end) {
    return false;
  }

  switch (prv_attribute_type(src->id)) {
    case AttributeTypeUuid:
      dest->uuid = *buffer;
      memcpy(*buffer, src->uuid, 16);
      break;
    case AttributeTypeString: {
      dest->cstring = (char *)*buffer;
      strncpy(dest->cstring, src->cstring, attribute_length);
      break;
    }
    case AttributeTypeStringList: {
      dest->string_list = (struct pbl_string_list *)*buffer;
      dest->string_list->serialized_byte_length = src->string_list->serialized_byte_length;
      memcpy(dest->string_list->data, src->string_list->data,
             src->string_list->serialized_byte_length);
      dest->string_list->data[src->string_list->serialized_byte_length] = '\0';
      break;
    }
    case AttributeTypeUint32List: {
      dest->uint32_list = (Uint32List *)*buffer;
      memcpy(dest->uint32_list, src->uint32_list, attribute_length);
      break;
    }
    default: {
      // don't need to deep copy non-strings
      break;
    }
  }

  *buffer += attribute_length;
  return true;
}

bool attribute_copy(Attribute *dest, const Attribute *src, uint8_t **buffer,
                    uint8_t *const buffer_end) {
  // shallow copy the attribute
  memcpy(dest, src, sizeof(Attribute));

  // deep copy strings into the buffer
  return prv_deep_copy_attribute(dest, src, buffer, buffer_end);
}

bool attribute_list_copy(AttributeList *out, const AttributeList *in, uint8_t *buffer,
                         uint8_t *const buffer_end) {
  out->num_attributes = in->num_attributes;
  uint8_t *write_ptr = buffer;
  out->attributes = (Attribute *)write_ptr;
  // shallow copy the attributes
  for (int i = 0; i < in->num_attributes; i++) {
    if (write_ptr + sizeof(Attribute) > buffer_end) {
      return false;
    }
    memcpy(&out->attributes[i], &in->attributes[i], sizeof(Attribute));
    write_ptr += sizeof(Attribute);
  }

  for (int i = 0; i < in->num_attributes; i++) {
    bool r =
        prv_deep_copy_attribute(&out->attributes[i], &in->attributes[i], &write_ptr, buffer_end);
    if (!r) {
      return false;
    }
  }

  return true;
}

size_t attribute_list_get_buffer_size(const AttributeList *list) {
  return (sizeof(Attribute) * list->num_attributes) + attribute_list_get_string_buffer_size(list);
}

size_t attribute_list_get_string_buffer_size(const AttributeList *list) {
  size_t size = 0;
  for (int i = 0; i < list->num_attributes; i++) {
    size += prv_get_attribute_length(&list->attributes[i]);
  }
  return size;
}

void attribute_list_add_cstring(AttributeList *list, AttributeId id, const char *cstring) {
  if (prv_attribute_type(id) != AttributeTypeString) {
    PBL_LOG_WRN("Adding attribute with type cstring for non-cstring attribute");
  }
  prv_add_attribute(list, id)->cstring = (char *)cstring;
}

void attribute_list_add_uint32(AttributeList *list, AttributeId id, uint32_t uint32) {
  if (prv_attribute_type(id) != AttributeTypeUint32) {
    PBL_LOG_WRN("Adding attribute with type uint32 for non-uint32_t attribute");
  }
  prv_add_attribute(list, id)->uint32 = uint32;
}

void attribute_list_add_time(AttributeList *list, AttributeId id, time_t time) {
  if (prv_attribute_type(id) != AttributeTypeTime) {
    PBL_LOG_WRN("Adding attribute with type time for non-time attribute");
  }
  attribute_set_time(prv_add_attribute(list, id), time);
}

time_t attribute_time(const Attribute *attribute) {
  return (int64_t)attribute->time_hi * ((int64_t)1 << 32) + attribute->time_lo;
}

void attribute_set_time(Attribute *attribute, time_t time) {
  const int64_t t = PBL_CLAMP((int64_t)time, ATTRIBUTE_TIME_MIN, ATTRIBUTE_TIME_MAX);
  attribute->time_lo = (uint32_t)t;
  attribute->time_hi = (int16_t)((t - attribute->time_lo) / ((int64_t)1 << 32));
}

void attribute_list_add_resource_id(AttributeList *list, AttributeId id, uint32_t resource_id) {
  if (prv_attribute_type(id) != AttributeTypeResourceId) {
    PBL_LOG_WRN(
        "Adding attribute with type ResourceId for non-ResourceId "
        "attribute");
  }
  prv_add_attribute(list, id)->uint32 = resource_id;
}

void attribute_list_add_uint8(AttributeList *list, AttributeId id, uint8_t uint8) {
  if (prv_attribute_type(id) != AttributeTypeUint8) {
    PBL_LOG_WRN("Adding attribute with type uint8 for non-uint8_t attribute");
  }
  prv_add_attribute(list, id)->uint8 = uint8;
}

void attribute_list_add_string_list(AttributeList *list, AttributeId id,
                                    struct pbl_string_list *string_list) {
  PBL_ASSERTN(prv_attribute_type(id) == AttributeTypeStringList);
  prv_add_attribute(list, id)->string_list = string_list;
}

void attribute_list_add_uint32_list(AttributeList *list, AttributeId id, Uint32List *uint32_list) {
  PBL_ASSERTN(prv_attribute_type(id) == AttributeTypeUint32List);
  prv_add_attribute(list, id)->uint32_list = uint32_list;
}

void attribute_list_init_list(uint8_t num_attributes, AttributeList *list_out) {
  *list_out = (AttributeList){
    .num_attributes = num_attributes,
    .attributes = pbl_zalloc_check(num_attributes * sizeof(Attribute))
  };
}

void attribute_list_destroy_list(AttributeList *list) {
  PBL_ASSERTN(list != nullptr);
  pbl_free(list->attributes);
}

bool attribute_check_serialized_list(const uint8_t *cursor, const uint8_t *val_end,
                                     uint8_t num_attributes, bool has_attribute[]) {
  for (int i = 0; i < num_attributes; i++) {
    if ((cursor + sizeof(SerializedAttributeHeader)) > val_end) {
      return false;
    }
    SerializedAttributeHeader *attrib_hdr = (SerializedAttributeHeader *)cursor;
    cursor += sizeof(SerializedAttributeHeader);
    switch (prv_attribute_type(attrib_hdr->id)) {
      case AttributeTypeUuid:
        if (attrib_hdr->length != 16)
          return false;
        break;
      case AttributeTypeString:
        // variable-length
        break;
      case AttributeTypeUint8:
        if (attrib_hdr->length != sizeof(uint8_t)) {
          return false;
        }
        break;
      case AttributeTypeResourceId:
      case AttributeTypeUint32:
        if (attrib_hdr->length != sizeof(uint32_t)) {
          return false;
        }
        break;
      case AttributeTypeTime:
        if (attrib_hdr->length != sizeof(uint32_t) && attrib_hdr->length != sizeof(int64_t)) {
          return false;
        }
        break;
      case AttributeTypeStringList:
        break;
      default:
        break;
    }
    cursor += attrib_hdr->length;
    if (cursor > val_end) {
      return false;
    } else if (attrib_hdr->id < NumAttributeIds) {
      // has_attribute is indexed by id, so a phone that knows an id this firmware doesn't must not
      // reach the write.
      has_attribute[attrib_hdr->id] = true;
    }
  }
  return true;
}

void attribute_init_string(Attribute *attribute, char *buffer, AttributeId attribute_id) {
  PBL_ASSERTN(attribute != nullptr);
  PBL_ASSERTN(buffer != nullptr);

  attribute->cstring = buffer;
  attribute->id = attribute_id;
}

Attribute *attribute_find(const AttributeList *attr_list, AttributeId id) {
  if (!attr_list) {
    return nullptr;
  }
  if (id == AttributeIdUnused) {
    return nullptr;
  }

  for (int i = 0; i < attr_list->num_attributes; i++) {
    if (attr_list->attributes[i].id == id) {
      return &attr_list->attributes[i];
    }
  }
  return nullptr;
}

const char *attribute_get_string(const AttributeList *attr_list, AttributeId id,
                                 char *default_value) {
  PBL_ASSERTN(attr_list != nullptr);
  if (id == AttributeIdUnused) {
    return default_value;
  }

  PBL_ASSERTN(prv_attribute_type(id) == AttributeTypeString);
  Attribute *attribute = attribute_find(attr_list, id);
  return attribute ? attribute->cstring : default_value;
}

struct pbl_string_list *attribute_get_string_list(const AttributeList *attr_list, AttributeId id) {
  PBL_ASSERTN(attr_list != nullptr);

  Attribute *attribute = attribute_find(attr_list, id);
  return attribute ? attribute->string_list : nullptr;
}

uint8_t attribute_get_uint8(const AttributeList *attr_list, AttributeId id, uint8_t default_value) {
  PBL_ASSERTN(attr_list != nullptr);

  //  HB TODO: test the type of id!
  Attribute *attribute = attribute_find(attr_list, id);
  return attribute ? attribute->uint8 : default_value;
}

uint32_t attribute_get_uint32(const AttributeList *attr_list, AttributeId id,
                              uint32_t default_value) {
  PBL_ASSERTN(attr_list != nullptr);

  //  HB TODO: test the type of id!
  Attribute *attribute = attribute_find(attr_list, id);
  return attribute ? attribute->uint32 : default_value;
}

time_t attribute_get_time(const AttributeList *attr_list, AttributeId id, time_t default_value) {
  PBL_ASSERTN(attr_list != nullptr);
  PBL_ASSERTN(prv_attribute_type(id) == AttributeTypeTime);

  Attribute *attribute = attribute_find(attr_list, id);
  return attribute ? attribute_time(attribute) : default_value;
}

Uint32List *attribute_get_uint32_list(const AttributeList *attr_list, AttributeId id) {
  PBL_ASSERTN(attr_list != nullptr);
  PBL_ASSERTN(prv_attribute_type(id) == AttributeTypeUint32List);
  Attribute *attribute = attribute_find(attr_list, id);
  return attribute ? attribute->uint32_list : nullptr;
}
