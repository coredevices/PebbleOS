# Rust: Ambient light

The {doc}`ambient light sample <../../drivers/als>` written in {doc}`Rust
<../../../development/build_system/rust>`, on the `pebbleos` crate.

`Als::board()` is the sensor of the board. `prime()` returns a guard, which
releases the sensor when dropped, so `main()` does it on an error too.

```{pebbleos-sample}
:path: samples/rust/drivers/als
:sources: src/lib.rs
:output:
```
