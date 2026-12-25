# Rust: Charger

The {doc}`charger sample <../../drivers/charger>` written in {doc}`Rust
<../../../development/build_system/rust>`, on the `pebbleos` crate.

`Listener<T>` holds the data its function gets, as `Timer<T>` does. It is a
static, as the class keeps it until `remove()`, and adding it twice fails. The
C sample also toggles charging with a button, which has no Rust API yet.

```{pebbleos-sample}
:path: samples/rust/drivers/charger
:sources: src/lib.rs
:output:
```
