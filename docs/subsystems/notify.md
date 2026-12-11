# Notify

`subsys/notify/` carries state changes from the code that owns a state to
the code that follows it. Its public API is `include/pbl/notify/notify.h`.

A channel holds the latest value of a state. Its owner defines it with
`PBL_NOTIFY_CHANNEL_DEFINE()`, declares it in its public header with
`PBL_NOTIFY_CHANNEL_DECLARE()`, and publishes new values with
`pbl_notify_publish()`. Until first published, the value is zeroed.

Listeners are defined with `PBL_NOTIFY_LISTENER_DEFINE()` next to the code
they drive, and collected at link time. Each names the work queue it runs
on. Publishing queues the listeners of the channel: any number of publishes
before a listener runs notify it once, and it reads the latest value with
`pbl_notify_read()`. Publishing allocates nothing, cannot fail and may be
done from an ISR. Values are copied with interrupts masked, so channels
should hold small values.

```c
// owner
PBL_NOTIFY_CHANNEL_DEFINE(foo_state, struct foo_state);

pbl_notify_publish(&foo_state, &(struct foo_state){...});

// listener
static void prv_foo_changed(const struct pbl_notify_channel *chan) {
  struct foo_state state;
  pbl_notify_read(chan, &state);
  ...
}

PBL_NOTIFY_LISTENER_DEFINE(bar_foo, foo_state, prv_foo_changed, &pbl_sys_workq);
```
