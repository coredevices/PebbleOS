/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

#include <stdbool.h>

#include <pbl/kernel/section.h>

#include <pebble/core/pebble_tasks.h>

/**
 * @defgroup observers Observers
 * @brief Notifications from a service to the code that observes it, run on the observer's task.
 *
 * A service defines what can be observed with OBSERVERS_DEFINE() and notifies with
 * observers_notify(). Any task, Main, the app or the worker, adds an observer with observer_add();
 * its function runs on that task, with the data of the notification. Apps and workers get it
 * through their event queue, Main through main_workq.
 *
 * @code{.c}
 * // service
 * OBSERVERS_DEFINE(foo_observers);
 *
 * observers_notify(&foo_observers, nullptr);
 *
 * // observer, on its own task
 * static void prv_foo_changed(void *data, void *context) {
 *   ...
 * }
 *
 * static struct observer s_foo_observer = {
 *   .observers = &foo_observers,
 *   .fn = prv_foo_changed,
 * };
 * observer_add(&s_foo_observer);
 * @endcode
 * @{
 */

/**
 * @brief Owner function called on Main when a task starts or stops observing.
 *
 * @param task Task.
 * @param observing Whether the task observes now.
 */
typedef void (*observers_changed_fn_t)(PebbleTask task, bool observing);

/** @brief Something that can be observed. */
struct observers {
  /** @cond INTERNAL_HIDDEN */
  void (*dispatch)(void *data);
  observers_changed_fn_t changed;
  PebbleTaskBitset tasks;
  /** @endcond */
};

/** @brief Observer function, run on the observer's task. */
typedef void (*observer_fn_t)(void *data, void *context);

/** @brief Observer, in the memory of the task that adds it. */
struct observer {
  /** @cond INTERNAL_HIDDEN */
  struct observer *next;
  /** @endcond */
  /** What is observed. */
  struct observers *observers;
  /** Function. */
  observer_fn_t fn;
  /** Context passed to @ref fn. */
  void *context;
};

/** @cond INTERNAL_HIDDEN */
struct observers__entry {
  struct observers *observers;
};

void observers__dispatch(struct observers *observers, void *data);
/** @endcond */

/**
 * @brief Declare observers defined in another file.
 *
 * @param _name Name.
 */
#define OBSERVERS_DECLARE(_name) extern struct observers _name

/**
 * @brief Define something that can be observed, telling its owner which tasks observe it.
 *
 * For owners that only work while observed, such as a sensor. @p _changed also runs for the
 * observers of a process that exits.
 *
 * @param _name Name.
 * @param _changed Function called on Main when a task starts or stops observing.
 */
#define OBSERVERS_DEFINE_TRACKED(_name, _changed)                                     \
  static void observers__dispatch_##_name(void *data);                                \
  struct observers _name = {                                                          \
    .dispatch = observers__dispatch_##_name,                                          \
    .changed = (_changed),                                                            \
  };                                                                                  \
  static const struct observers__entry observers__entry_##_name PBL_ITERABLE_SECTION( \
      const struct observers__entry, observers, #_name) = {                           \
    .observers = &_name                                                               \
  };                                                                                  \
  static void observers__dispatch_##_name(void *data) {                               \
    observers__dispatch(&_name, data);                                                \
  }

/**
 * @brief Define something that can be observed.
 *
 * @param _name Name.
 */
#define OBSERVERS_DEFINE(_name) OBSERVERS_DEFINE_TRACKED(_name, nullptr)

/**
 * @brief Add an observer for the calling task, run after the ones added before. Adding it again
 * does nothing.
 *
 * @param observer Observer, which must stay valid until removed.
 */
void observer_add(struct observer *observer);

/**
 * @brief Remove an observer of the calling task.
 *
 * @param observer Observer.
 */
void observer_remove(struct observer *observer);

/**
 * @brief Run the observers of every task with @p data, on their own tasks.
 *
 * @param observers What is observed.
 * @param data Data for the observers, which must stay valid until they have all run.
 */
void observers_notify(struct observers *observers, void *data);

/**
 * @brief Forget the observers of a task, as it exits.
 *
 * @param task Task.
 */
void observers_clear_task(PebbleTask task);

/** @} */
