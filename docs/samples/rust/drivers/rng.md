# Rust: Random numbers

The {doc}`random number sample <../../drivers/rng>` written in {doc}`Rust
<../../../development/build_system/rust>`, on the `pebbleos` crate.

`fill()` fills a slice with random bytes; the sample reads words with
`next_u32()`.

```{pebbleos-sample}
:path: samples/rust/drivers/rng
:sources: src/lib.rs
:output:
```
