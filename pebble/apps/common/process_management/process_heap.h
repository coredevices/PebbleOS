/* SPDX-FileCopyrightText: 2024 Google LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>

#include <pebble/core/pebble_tasks.h>

struct pbl_heap;
typedef struct PebbleProcessMd PebbleProcessMd;

//! Initialize the heap of an app or worker over [start, end), owned by @p task, with the
//! exception handlers (corruption and double-free) the process' SDK expects.
void process_heap_init(struct pbl_heap *heap, PebbleTask task, void *start, void *end,
                       bool enable_heap_fuzzing, const PebbleProcessMd *app_md);
