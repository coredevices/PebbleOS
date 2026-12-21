# Testing

PebbleOS has two test suites, which check different things:

| | Unit tests | Integration tests |
| --- | --- | --- |
| What | Individual modules, against fakes and stubs | The whole firmware, as it ships |
| Where | On the host | On the emulator, the native simulator or a watch |
| Written in | C, with an in-tree framework | Python, with [pytest](https://docs.pytest.org) |
| Lives in | `tests/unit/`, `pebble/tests/unit/` | `tests/integration/`, `pebble/tests/integration/` |
| Run with | {doc}`../../pbl/test` | {doc}`../../pbl/itest` |

Unit tests are fast and precise: they build a few firmware sources for the
host, so a module's behaviour can be checked in isolation, including
rendering against reference images. Integration tests drive the running
firmware from the outside, pressing buttons, comparing screenshots,
reading logs and measuring current, so they catch what only shows up once
everything runs together.

CI runs the unit tests on every change to the sources, and the integration
tests on the three emulator boards, for both the normal and the recovery
firmware. A lab watch runs them on real hardware as well.

The app SDK has tests of its own in `pebble/tests/sdk/`: they build
fixture projects with an SDK as a developer would, check the bundle and
the binaries, and run the binaries of the `rv32imc` ABI, which no watch
runs yet, in a small emulator ({doc}`../../sdk/platforms`).

The network stack has {doc}`tests of its own <network>`, against a real host
stack in a container, the Wi-Fi station {doc}`others <wifi>`, against
access points on simulated radios, and {doc}`CANopen <canopen>` its own,
against the masters of its samples on a virtual CAN bus. These conformance tests live in
`tests/conformance/`, and the fuzzers of the network stack in `tests/fuzz/`.

```{toctree}
:hidden:

unit.md
integration.md
network.md
wifi.md
canopen.md
```
