# Rust: RTC alarm

The {doc}`RTC alarm sample <../../drivers/rtc_alarm>` written in {doc}`Rust
<../../../development/build_system/rust>`, on the `pebbleos` crate.

`Alarm<T>` holds the data its function gets, here the semaphore that wakes
`main()`. It is a static, as the interrupt may use it at any time.

```{pebbleos-sample}
:path: samples/rust/drivers/rtc_alarm
:sources: src/lib.rs
:output:
```
