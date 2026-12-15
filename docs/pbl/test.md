# `pbl test`

Build and run the unit tests of every unit test root (`tests.unit` in
`pbl.yml`) on the host. They are a CMake project of their own, configured
into `build-test/`; anything `pbl test` does not recognize is passed to
ctest.

```shell
pbl test
pbl test -R animation
pbl test --coverage
pbl test --fuzz test_persist
```

{doc}`../development/tests/unit` covers selecting, writing and debugging
tests, and fuzzing syscalls with `--fuzz`.

## Options

```{pbl-command} test
```
