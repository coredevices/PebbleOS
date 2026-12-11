# Notify

`subsys/notify/` carries state changes from the code that owns a state to
the code that follows it. Its public API is `include/pbl/notify/notify.h`.

## Channels

A channel holds the latest value of a state. Its owner defines it with
`PBL_NOTIFY_CHANNEL_DEFINE()`, declares it in its public header with
`PBL_NOTIFY_CHANNEL_DECLARE()`, and publishes new values with
`pbl_notify_publish()`. A channel defined with `PBL_NOTIFY_SIGNAL_DEFINE()`
has no value, for events that carry no state.

```c
PBL_NOTIFY_CHANNEL_DEFINE(foo_state, struct foo_state);

pbl_notify_publish(&foo_state, &(struct foo_state){...});
```

`pbl_notify_read()` copies the latest value, and returns the number of
publishes so far. Values are copied with interrupts masked, so channels
should hold small values. Until first published, the value is zeroed.

## Listeners

Listeners are defined with `PBL_NOTIFY_LISTENER_DEFINE()` next to the code
they drive, and collected at link time. A listener names the work queue its
function runs on:

- With a work queue, publishing queues the listener. Any number of
  publishes before it runs notify it once, and it reads the latest value.
  Publishing allocates nothing and cannot fail.
- Without one, the function runs in the context of the publisher before
  `pbl_notify_publish()` returns, which may be an ISR. It must not block.

```c
static void prv_foo_changed(struct pbl_notify_channel *chan, void *user_data) {
  struct foo_state state;
  pbl_notify_read(chan, &state);
  ...
}

PBL_NOTIFY_LISTENER_DEFINE(bar_foo, foo_state, prv_foo_changed, nullptr, &pbl_sys_workq);
```

Code that follows a channel for a while only, such as a window, adds a
listener with `pbl_notify_listener_add()` and removes it with
`pbl_notify_listener_remove()`. Listeners added at runtime always run on a
work queue.

`pbl_notify_publish()` is ISR-safe. A listener that publishes on its own
channel is notified again.
