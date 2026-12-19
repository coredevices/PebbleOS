# EtherCAT: Drive

This sample runs a CiA 402 drive with a simulated motor on the board's
EtherCAT slave controller, as a CANopen node over EtherCAT: its dictionary has
an `ethercat` section, so its SDO and emergency messages go in the mailbox and
its PDOs in the process data. The outputs carry the controlword, the mode of
operation and the target position and velocity; the inputs the statusword,
the mode shown and the actual position and velocity.

The motor is the control loop of the {doc}`CANopen drive <../canopen/drive>`,
running every millisecond in the tick interrupt and sharing only atomics with
the node: in profile and cyclic synchronous velocity, its velocity follows the
target with a 200 ms time constant; in cyclic synchronous position, its
position follows the target with a 20 ms one. The SYNC callback, called every
process data cycle, on SYNC0 when the master activates the distributed clocks,
hands it the targets the outputs brought and reports what it does for the
inputs. Writing an error code to object 0x2000 makes the drive fault with it,
raising an emergency.

`master.py` drives it, with the EtherCAT master package for Python it imports
(the test container's `Dockerfile` installs it): it maps
the process data, activates SYNC0 every 2 ms, takes the drive to Op, enables it
in cyclic synchronous velocity and position and in profile velocity, checking
that it follows its targets, and quick stops it. On a native build, the
controller is on one end of a veth pair (see {doc}`../../../drivers/esc`):

```shell
sudo ip link add ecat0 type veth peer name ecat1
sudo ip link set ecat0 up
sudo ip link set ecat1 up
sudo ./build/pebbleos -E ecat1
sudo samples/subsys/ethercat/drive/master.py --interface ecat0
```

The {doc}`EtherCAT tests <../../../development/tests/ethercat>` run both in a
container.

```{pebbleos-sample}
:path: samples/subsys/ethercat/drive
:sources: od.yaml src/main.c master.py
:output:
```
