# CANopen tests

The CANopen tests run the CANopen samples as native builds on a Linux virtual
CAN interface, `vcan0`, the SocketCAN controller of the native board, and
drive them with the masters of the samples, written with
[python-can](https://python-can.readthedocs.io) and
[canopen](https://canopen.readthedocs.io). They live in
`tests/conformance/canopen/`, with [pytest](https://docs.pytest.org):

- `samples/subsys/canopen/drive`, a CiA 402 drive of a motor simulated in the
  application, in profile and cyclic synchronous velocity modes.

## Running them

The tests need a Linux kernel with the `vcan` module, and the right to create
network interfaces, so they run in a container with a network of its own:

```shell
sudo modprobe vcan
tests/conformance/canopen/run.sh
```

The script builds the container's image, builds the samples for `native`, and
runs pytest; arguments go to pytest, such as `-k drive`. The builds are kept
in a Docker volume of each checkout between runs.

Some container runtimes on macOS run a kernel without CAN support: run the
tests there in a Linux virtual machine whose kernel has the module.

## Running a sample by hand

On a Linux host, a native build joins a CAN interface with its `-n` option,
and the master of the sample takes the EDS of the build:

```shell
sudo ip link add dev vcan0 type vcan
sudo ip link set vcan0 up
pbl configure --board native samples/subsys/canopen/drive
pbl build
pbl run -- -n vcan0
samples/subsys/canopen/drive/master.py --interface socketcan --channel vcan0 \
  --eds build/canopen/od.eds
```

`candump vcan0`, from can-utils, shows the frames on the bus.
