/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/i18n/i18n.h>

#include <applib/applib_malloc.auto.h>
#include <pebble/services/timeline/attribute.h>
#include <pebble/services/timeline/metricgroup.h>

MetricGroup *metric_group_create(int max_num_items, size_t max_item_string_size) {
  const size_t max_list_size = PBL_STRING_LIST_SIZE(max_num_items, max_item_string_size);
  MetricGroup *metric = applib_zalloc(sizeof(MetricGroup));
  *metric = (MetricGroup){
    .names = applib_zalloc(max_list_size),
    .values = applib_zalloc(max_list_size),
    .icons = applib_zalloc(Uint32ListSize(max_num_items)),
    .max_num_items = max_num_items,
    .max_item_string_size = max_item_string_size,
  };
  return metric;
}

void metric_group_destroy(MetricGroup *metric_group) {
  if (!metric_group) {
    return;
  }
  applib_free(metric_group->names);
  applib_free(metric_group->values);
  applib_free(metric_group->icons);
  applib_free(metric_group);
}

bool metric_group_add_item(MetricGroup *metric_group, const char *name_i18n, const char *value,
                           TimelineResourceId icon, void *i18n_owner) {
  if (metric_group->num_items >= metric_group->max_num_items) {
    return false;
  }
  const size_t max_list_size =
      PBL_STRING_LIST_SIZE(metric_group->max_num_items, metric_group->max_item_string_size);
  pbl_string_list_add_string(metric_group->names, max_list_size,
                             pbl_i18n_get(name_i18n, i18n_owner),
                             metric_group->max_item_string_size);
  pbl_string_list_add_string(metric_group->values, max_list_size, value,
                             metric_group->max_item_string_size);
  metric_group->icons->values[metric_group->num_items++] = icon;
  metric_group->icons->num_values = metric_group->num_items;
  return true;
}
