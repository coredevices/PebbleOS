# EtherCAT tests

The EtherCAT tests run the EtherCAT drive sample,
`samples/subsys/ethercat/drive`, as a native build on one end of a veth pair,
whose POSIX slave controller processes the frames, and drive it from the other
end with a real EtherCAT master, in Python. They live in
`tests/conformance/ethercat/`, with [pytest](https://docs.pytest.org), and
check, each on a newly started device:

- the scan: one slave, whose SII identity and name are the dictionary's;
- the state machine: every change up and down, the changes refused with their
  AL status code (invalid, unknown, Boot, process data SyncManagers not
  configured, SYNC0 cycle too short) and the error acknowledge;
- SDO: expedited, normal and segmented uploads and downloads, the abort codes
  of missing objects, read-only objects and complete access;
- PDO: the process data size, a shorter TxPDO assignment made in PreOp taken on
  the next SafeOp, and assignments refused in SafeOp;
- CiA 402 over the process data: the controlword sequence to operation
  enabled, velocity and position following their targets in cyclic
  synchronous velocity and position and in profile velocity, and the abort
  connection reaction when the master leaves Op;
- distributed clocks: cycles on SYNC0 every millisecond, the process data
  flowing for 5 seconds with no working counter error, and new inputs on SYNC0
  without frames from the master;
- emergency: a drive fault reaching the master as a CoE emergency;
- the sample's `master.py`, with and without distributed clocks.

The outputs watchdog is not tested: the POSIX controller's watchdogs never
expire.

## Running them

The tests need the right to create network interfaces and raw sockets, so they
run in a container with a network of its own:

```shell
tests/conformance/ethercat/run.sh
```

The script builds the container's image, builds the sample for `native` once
per session, and runs pytest; arguments go to pytest, such as `-k sdo`. The
build is kept in a Docker volume of each checkout between runs.
