/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdint.h>
#include <stdio.h>

#include <pebble/resource/resource.h>

ResAppNum sys_get_current_resource_num(void);

//! One bit for each app whose resources were sized or read; reset by the test
extern uint32_t g_fake_resource_app_nums_read;

uint32_t sys_resource_load_file_as_resource(const char *filepath, const char *filename);

//! Like \ref sys_resource_load_file_as_resource, for a resource made up by the test
uint32_t sys_resource_load_bytes_as_resource(const void *bytes, size_t size);

size_t sys_resource_size(ResAppNum app_num, uint32_t handle);

size_t sys_resource_load_range(ResAppNum app_num, uint32_t id, uint32_t start_bytes,
                               uint8_t *buffer, size_t num_bytes);

const uint8_t *sys_resource_read_only_bytes(ResAppNum app_num, uint32_t resource_id,
                                            size_t *num_bytes_out);

uint32_t sys_resource_get_and_cache(ResAppNum app_num, uint32_t resource_id);

bool sys_resource_is_valid(ResAppNum app_num, uint32_t resource_id);

void fake_resource_syscalls_cleanup(void);
