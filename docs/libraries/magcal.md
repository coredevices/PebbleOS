# Magnetometer calibration

Magnetometer calibration corrects the hard and soft iron distortion of a
magnetometer, online, from the samples it reads as the device moves.

| | |
| --- | --- |
| Directory | `lib/magcal` |
| Header | `pbl/magcal/magcal.h` |
| Kconfig | `CONFIG_MAGCAL`, selected by the code that uses it |
| API | {apidoc}`API reference <magcal>` |

## Model

Iron near the sensor adds a constant field, the _hard iron_ offset, and
other material bends the field, the _soft iron_ distortion, so that the
samples of a constant field turned in every direction lie on an ellipsoid
rather than a sphere around zero. A calibration maps them back onto a sphere:

```text
corrected = soft × (raw − offset)
```

where `soft` is a symmetric 3×3 matrix and the sphere's radius is the field
strength.

## Fitting

Each sample falls in one of 54 direction bins, 3×3 cells on each face of a
cube around the current center, and replaces the previous sample of that bin,
so that an orientation held for long does not outweigh the others. Samples
close to the center are ignored.

Every 6 new samples, the bins are fit again:

- From 12 bins, a least squares sphere fit gives the offset and the field,
  with 4 parameters.
- From 30 bins, an ellipsoid fit adds the soft iron correction, with 10
  parameters, kept only if it fits clearly better than the sphere.

A fit is rejected when the samples lie close to a plane, as when turning
about a single axis, when the field is outside the configured range, when
the correction stretches one axis more than 1.6 times another, or when the
samples are more than 15% RMS off the fitted field. A new fit replaces the
calibration only when it fits the samples clearly better.

The current calibration is checked against the same samples at every refit.
When it no longer fits them and nothing else does, as after the device moved
next to other iron, the samples are dropped and collected again. They are
also dropped when samples keep landing more than 15% off the field: binned
around an offset that moved far, they would fill too few bins to refit.
Either way, they are then binned around their own center until a new fit
replaces the calibration.

## Configuration and persistence

Samples are in any unit, the one of the limits of `struct
pbl_magcal_config`: the plausible range of the field strength, and the
distance to the center below which a sample is ignored.
`PBL_MAGCAL_CONFIG_EARTH_UT` gives them for the Earth's field in microtesla.

The library keeps no state of its own. A caller that keeps a calibration
across restarts saves `struct pbl_magcal_params` and passes it to
`pbl_magcal_init()`. It is ignored unless its model is known, its values are
finite and its field is within the limits, and is then checked against the
next samples:
`pbl_magcal_is_verified()` tells whether that happened yet.

{doc}`../samples/lib/magcal` runs it on a device turned by hand.
