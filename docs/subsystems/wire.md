# Wire

`subsys/wire/` carries notifications from publishers, the code that owns a
state or a stream, to the subscribers that follow it. Its public API is
`include/pbl/wire/wire.h`.

## Channels

The owner defines a channel with `PBL_WIRE_CHANNEL_DEFINE()`, declares it
in its public header with `PBL_WIRE_CHANNEL_DECLARE()`, and publishes with
`pbl_wire_publish()`. Each notification carries a datum that fits in a
pointer: a small value packed in it, or a token the subscriber hands back to
the owner to read more. Subscribers usually read the current state from the
owner's getters instead of relying on the datum.

## Subscribers and domains

A subscriber is a node owned by the code it drives: a channel, a function and
a context. Subscribers belong to a domain, the context they run in. A domain
is a work queue, defined with `PBL_WIRE_WORKQ_DOMAIN_DEFINE()`, or any
other context with a queue of calls, defined with
`PBL_WIRE_DOMAIN_DEFINE()` and a pair of operations: queue a call in the
domain, and tell whether the caller runs in it. `pbl_wire_sys_workq` is the
domain of the system work queue.

Publishing queues one call to each domain with subscribers of the channel.
That call runs the domain's subscribers of the channel in the order they
subscribed. Publishing allocates nothing and may be done from an ISR. A domain
whose queue is full drops the notification and logs it.

`pbl_wire_subscribe()` and `pbl_wire_unsubscribe()` add and remove a
subscriber in the domain of the caller. A subscriber's function may
unsubscribe any subscriber of its domain, and the ones it subscribes wait for
the next notification. `PBL_WIRE_SUBSCRIBER_DEFINE()` defines a subscriber at build time
instead, in a named domain, for as long as the system runs.

Subscribing and unsubscribing are syscalls. A domain defined with
`PBL_WIRE_USER_DOMAIN_DEFINE()` serves an unprivileged process: its
subscribers live in the process' memory, the head of the list is kept where
the process can read but not write it, and the nodes are checked whenever a
syscall walks them. Such a process may only subscribe to the channels defined
with `PBL_WIRE_USER_CHANNEL_DEFINE()`. `pbl_wire_domain_clear()` drops all
the subscribers of a domain, e.g. once its process has exited.

`pbl_wire_publish_except()` publishes to every domain but one, for a
notification one of them must not get.

## Tracking subscribers

`PBL_WIRE_CHANNEL_DEFINE_TRACKED()` names a function the owner wants called
when a domain gains its first subscriber of the channel or loses its last,
e.g. to power a sensor only while someone subscribes. It runs on the work queue
the owner names, and changes coalesce until it runs. Build-time subscribers do
not count.

```c
// owner
PBL_WIRE_CHANNEL_DEFINE(foo_chan);

pbl_wire_publish(&foo_chan, (void *)(uintptr_t)level);

// subscriber
static void prv_foo_changed(void *data, void *context) {
  const uint32_t level = (uint32_t)(uintptr_t)data;
  ...
}

static struct pbl_wire_subscriber s_foo_sub = {
  .chan = &foo_chan,
  .fn = prv_foo_changed,
};

pbl_wire_subscribe(&s_foo_sub);
```
