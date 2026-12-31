# Rust: Flash

The {doc}`flash sample <../../drivers/flash>` written in {doc}`Rust
<../../../development/build_system/rust>`, on the `pebbleos` crate.

Reading is safe. `write()` and `erase()` are `unsafe`: the flash may hold the
code that runs, and only the caller knows which range is its own.

```{pebbleos-sample}
:path: samples/rust/drivers/flash
:sources: src/lib.rs
:output:
```
