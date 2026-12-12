/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include <pbl/kernel/compiler.h>

#include <pebble/process_management/pebble_process_md.h>
#include <pebble/process_management/process_loader.h>

void *PBL_WEAK process_loader_load(const PebbleProcessMd *app_md, PebbleTask task,
                                   struct pbl_memory_segment *segment) {
  return app_md->main_func;
}
