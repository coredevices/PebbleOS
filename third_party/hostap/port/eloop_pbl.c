/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#include "eloop_pbl.h"

#include <errno.h>

#include <pbl/kernel/mutex.h>
#include <pbl/kernel/sem.h>
#include <pbl/util/size.h>

// clang-format off
#include "includes.h"

#include "common.h"
#include "eloop.h"
#include "list.h"
// clang-format on

struct prv_timeout {
  struct dl_list list;
  struct os_reltime time;
  void *eloop_data;
  void *user_data;
  eloop_timeout_handler handler;
};

struct prv_call {
  void (*fn)(void *ctx);
  void *ctx;
};

static struct dl_list s_timeouts;
static struct prv_call s_calls[CONFIG_WPA_SUPPLICANT_CALLS];
static size_t s_calls_head;
static size_t s_calls_num;
static PBL_MUTEX_DEFINE(s_calls_lock);
static PBL_SEM_DEFINE(s_wake, 0U, 1U);
static bool s_terminate;

int eloop_pbl_post(void (*fn)(void *ctx), void *ctx) {
  int ret = -ENOBUFS;

  pbl_mutex_lock(&s_calls_lock, PBL_FOREVER);
  if (s_calls_num < PBL_ARRAY_SIZE(s_calls)) {
    s_calls[(s_calls_head + s_calls_num) % PBL_ARRAY_SIZE(s_calls)] =
        (struct prv_call){.fn = fn, .ctx = ctx};
    s_calls_num++;
    ret = 0;
  }
  pbl_mutex_unlock(&s_calls_lock);

  pbl_sem_give(&s_wake);

  return ret;
}

static bool prv_next_call(struct prv_call *call) {
  bool found = false;

  pbl_mutex_lock(&s_calls_lock, PBL_FOREVER);
  if (s_calls_num > 0U) {
    *call = s_calls[s_calls_head];
    s_calls_head = (s_calls_head + 1U) % PBL_ARRAY_SIZE(s_calls);
    s_calls_num--;
    found = true;
  }
  pbl_mutex_unlock(&s_calls_lock);

  return found;
}

int eloop_init(void) {
  dl_list_init(&s_timeouts);
  s_terminate = false;

  return 0;
}

int eloop_register_read_sock(int sock, eloop_sock_handler handler, void *eloop_data,
                             void *user_data) {
  return -1;
}

void eloop_unregister_read_sock(int sock) {
}

int eloop_register_sock(int sock, eloop_event_type type, eloop_sock_handler handler,
                        void *eloop_data, void *user_data) {
  return -1;
}

void eloop_unregister_sock(int sock, eloop_event_type type) {
}

int eloop_register_event(void *event, size_t event_size, eloop_event_handler handler,
                         void *eloop_data, void *user_data) {
  return -1;
}

void eloop_unregister_event(void *event, size_t event_size) {
}

int eloop_register_timeout(unsigned int secs, unsigned int usecs, eloop_timeout_handler handler,
                           void *eloop_data, void *user_data) {
  struct prv_timeout *timeout;
  struct prv_timeout *pos;

  timeout = os_zalloc(sizeof(*timeout));
  if (timeout == NULL) {
    return -1;
  }

  os_get_reltime(&timeout->time);
  timeout->time.sec += (os_time_t)secs + (os_time_t)(usecs / 1000000U);
  timeout->time.usec += (os_time_t)(usecs % 1000000U);
  if (timeout->time.usec >= 1000000) {
    timeout->time.sec++;
    timeout->time.usec -= 1000000;
  }
  timeout->eloop_data = eloop_data;
  timeout->user_data = user_data;
  timeout->handler = handler;

  dl_list_for_each(pos, &s_timeouts, struct prv_timeout, list) {
    if (os_reltime_before(&timeout->time, &pos->time)) {
      dl_list_add(pos->list.prev, &timeout->list);
      return 0;
    }
  }
  dl_list_add_tail(&s_timeouts, &timeout->list);

  return 0;
}

static void prv_remove(struct prv_timeout *timeout) {
  dl_list_del(&timeout->list);
  os_free(timeout);
}

static bool prv_matches(const struct prv_timeout *timeout, eloop_timeout_handler handler,
                        void *eloop_data, void *user_data) {
  return timeout->handler == handler &&
         (timeout->eloop_data == eloop_data || eloop_data == ELOOP_ALL_CTX) &&
         (timeout->user_data == user_data || user_data == ELOOP_ALL_CTX);
}

int eloop_cancel_timeout(eloop_timeout_handler handler, void *eloop_data, void *user_data) {
  struct prv_timeout *timeout;
  struct prv_timeout *next;
  int removed = 0;

  dl_list_for_each_safe(timeout, next, &s_timeouts, struct prv_timeout, list) {
    if (prv_matches(timeout, handler, eloop_data, user_data)) {
      prv_remove(timeout);
      removed++;
    }
  }

  return removed;
}

static struct prv_timeout *prv_find(eloop_timeout_handler handler, void *eloop_data,
                                    void *user_data) {
  struct prv_timeout *timeout;

  dl_list_for_each(timeout, &s_timeouts, struct prv_timeout, list) {
    if (timeout->handler == handler && timeout->eloop_data == eloop_data &&
        timeout->user_data == user_data) {
      return timeout;
    }
  }

  return NULL;
}

static void prv_remaining(struct prv_timeout *timeout, struct os_reltime *remaining) {
  struct os_reltime now;

  os_get_reltime(&now);
  if (os_reltime_before(&now, &timeout->time)) {
    os_reltime_sub(&timeout->time, &now, remaining);
  } else {
    remaining->sec = 0;
    remaining->usec = 0;
  }
}

int eloop_cancel_timeout_one(eloop_timeout_handler handler, void *eloop_data, void *user_data,
                             struct os_reltime *remaining) {
  struct prv_timeout *timeout = prv_find(handler, eloop_data, user_data);

  remaining->sec = 0;
  remaining->usec = 0;

  if (timeout == NULL) {
    return 0;
  }

  prv_remaining(timeout, remaining);
  prv_remove(timeout);

  return 1;
}

int eloop_is_timeout_registered(eloop_timeout_handler handler, void *eloop_data, void *user_data) {
  return (prv_find(handler, eloop_data, user_data) != NULL) ? 1 : 0;
}

// Replace the timeout if the requested time and what remains of it compare as asked
static int prv_reschedule(unsigned int secs, unsigned int usecs, eloop_timeout_handler handler,
                          void *eloop_data, void *user_data, bool shorten) {
  struct prv_timeout *timeout = prv_find(handler, eloop_data, user_data);
  struct os_reltime requested = {.sec = (os_time_t)secs, .usec = (os_time_t)usecs};
  struct os_reltime remaining;
  bool replace;

  if (timeout == NULL) {
    return -1;
  }

  prv_remaining(timeout, &remaining);
  replace = shorten ? os_reltime_before(&requested, &remaining)
                    : os_reltime_before(&remaining, &requested);
  if (!replace) {
    return 0;
  }

  prv_remove(timeout);
  eloop_register_timeout(secs, usecs, handler, eloop_data, user_data);

  return 1;
}

int eloop_deplete_timeout(unsigned int req_secs, unsigned int req_usecs,
                          eloop_timeout_handler handler, void *eloop_data, void *user_data) {
  return prv_reschedule(req_secs, req_usecs, handler, eloop_data, user_data, true);
}

int eloop_replenish_timeout(unsigned int req_secs, unsigned int req_usecs,
                            eloop_timeout_handler handler, void *eloop_data, void *user_data) {
  return prv_reschedule(req_secs, req_usecs, handler, eloop_data, user_data, false);
}

int eloop_register_signal(int sig, eloop_signal_handler handler, void *user_data) {
  return 0;
}

int eloop_register_signal_terminate(eloop_signal_handler handler, void *user_data) {
  return 0;
}

int eloop_register_signal_reconfig(eloop_signal_handler handler, void *user_data) {
  return 0;
}

int eloop_sock_requeue(void) {
  return 0;
}

static pbl_timeout_t prv_next_wait(void) {
  struct prv_timeout *timeout = dl_list_first(&s_timeouts, struct prv_timeout, list);
  struct os_reltime remaining;

  if (timeout == NULL) {
    return PBL_FOREVER;
  }

  prv_remaining(timeout, &remaining);

  return PBL_MSEC((uint32_t)remaining.sec * 1000U + ((uint32_t)remaining.usec + 999U) / 1000U);
}

static void prv_run_expired(void) {
  for (;;) {
    struct prv_timeout *timeout = dl_list_first(&s_timeouts, struct prv_timeout, list);
    eloop_timeout_handler handler;
    struct os_reltime now;
    void *eloop_data;
    void *user_data;

    if (timeout == NULL) {
      return;
    }

    os_get_reltime(&now);
    if (os_reltime_before(&now, &timeout->time)) {
      return;
    }

    handler = timeout->handler;
    eloop_data = timeout->eloop_data;
    user_data = timeout->user_data;
    prv_remove(timeout);
    handler(eloop_data, user_data);
  }
}

void eloop_run(void) {
  struct prv_call call;

  while (!s_terminate) {
    (void)pbl_sem_take(&s_wake, prv_next_wait());

    while (!s_terminate && prv_next_call(&call)) {
      call.fn(call.ctx);
    }

    prv_run_expired();
  }
}

void eloop_terminate(void) {
  s_terminate = true;
  pbl_sem_give(&s_wake);
}

void eloop_destroy(void) {
  struct prv_timeout *timeout;
  struct prv_timeout *next;

  dl_list_for_each_safe(timeout, next, &s_timeouts, struct prv_timeout, list) {
    prv_remove(timeout);
  }
}

int eloop_terminated(void) {
  return s_terminate ? 1 : 0;
}

void eloop_wait_for_read_sock(int sock) {
}
