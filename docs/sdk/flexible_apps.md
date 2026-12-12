# Moving an app to flexible binaries

A project built for platforms by name gets a binary for each, and runs in a
bezel on every display it has no binary for. A flexible project gets one
binary that fills every watch
({doc}`platforms`, {doc}`app_build`). This page is about what changes in the
project and its source.

## Opting in

In the `pebble` object of `package.json`:

```json
"flexible": true
```

Without `targetPlatforms` that builds `any`, one binary for every display,
and nothing else. To keep reaching the frozen platforms, name them:

```json
"flexible": true,
"targetPlatforms": ["any", "aplite", "basalt", "chalk", "diorite"]
```

An entry may narrow the binary down to a shape or a colour depth, as
`rect~color` does. Such a binary knows what it was narrowed to when it is
built, and is for those watches only.

A flexible project builds with CMake; `pebble convert-project` ports a
`wscript`.

It builds an app bundle, `<project>.pbb`, in place of a pbw. That is what is
published: the app store makes the pbw for each watch out of it, and
`pebble install` does so for the watch at hand ({doc}`platforms`).

## What the build tells you, and what it does not

A flexible binary is compiled without `PBL_DISPLAY_WIDTH`,
`PBL_DISPLAY_HEIGHT` and `PBL_PLATFORM_<NAME>`, so code that uses the first
two no longer compiles. Most of what ties an app to a display compiles
anyway:

| In the source | What happens in a flexible binary | Who finds it |
| --- | --- | --- |
| `PBL_DISPLAY_WIDTH`, `PBL_DISPLAY_HEIGHT` | Does not compile | The compiler |
| `GRect(0, 0, 144, 168)`, a literal size | Compiles; drawn for one display | `pebble doctor` |
| A table of points, `#define TOP_RIGHT 72` | Compiles; drawn for one display | Running it |
| `#if defined(PBL_PLATFORM_EMERY)` | Compiles; takes the `#else` everywhere | `pebble doctor` |
| `#if defined(PBL_HEALTH)` | Compiles; the feature is left out | `pebble doctor` |
| `#if defined(PBL_ROUND)`, `#if defined(PBL_COLOR)` | Does not compile in a binary for both | The compiler |
| `PBL_IF_ROUND_ELSE(a, b)`, `COLOR_FALLBACK(a, b)` | Asks the watch when it runs | Nothing to find |
| `PBL_IF_HEALTH_ELSE(a, b)` | Asks the watch when it runs | Nothing to find |
| A resource with `"targetPlatforms": ["emery"]` | In no flexible binary | Configuring warns |

So build it, run `pebble doctor`, and then look at it on more than one
display: the native simulators of Emery, Flint and Gabbro are three.

## Display size

Take every position and size from the bounds of the window or layer.

```c
// Before: the middle of a 144 x 168 display
s_text_layer = text_layer_create(GRect(0, 72, bounds.size.w, 20));

// After
s_text_layer = text_layer_create(GRect(0, bounds.size.h / 2 - 12, bounds.size.w, 20));
```

A layout written for one display often measures from its edges or its
centre. Keep the offset and measure it from the bounds:

```c
// Before
GRect(46, 114, 27, 20)

// After: 26 left of the centre, 30 below it
const GPoint center = grect_center_point(&bounds);
GRect(center.x - 26, center.y + 30, 27, 20)
```

Constants that stand for a display become expressions of the bounds:

```c
// Before: the corners of a 144 x 168 display, as lengths along its perimeter
#define TOP_RIGHT 72
#define BOT_RIGHT 240

// After
#define DISPLAY (layer_get_bounds(window_get_root_layer(s_window)).size)
#define TOP_RIGHT (DISPLAY.w / 2)
#define BOT_RIGHT (TOP_RIGHT + DISPLAY.h)
```

A table of points drawn for one display, the hour marks of a watchface for
one, is the largest change: compute the points from the bounds, or scale the
table when the window loads. A table that was `const` then lives in RAM.

## Shape and colour depth

One binary runs on round and rectangular, colour and black and white
displays, so it finds out which when it runs. `PBL_IF_ROUND_ELSE`,
`PBL_IF_RECT_ELSE`, `PBL_IF_COLOR_ELSE`, `PBL_IF_BW_ELSE` and
`COLOR_FALLBACK` ask the watch, as `platform_display_is_round()` and
`platform_display_is_color()` do, and so does what goes by the shape:
`ACTION_BAR_WIDTH`, `STATUS_BAR_LAYER_HEIGHT`. Code that uses them in a
function works as it did. What no longer works:

- They are not constants, so they cannot set a `static` or size an array.
  Set the value when the app starts, and size the array for the larger
  case. The compiler says so for a `static`, a `case` and an array outside
  a function; an array in a function compiles, with its size worked out
  when it runs.
- `#if defined(PBL_ROUND)` and `#if defined(PBL_COLOR)` do not compile:
  neither define is given, so either branch would be for no display, and
  the compiler refuses the name. Use the macros or the two functions, or
  narrow `targetPlatforms` down to what the code was written for. The
  names are refused from the end of `pebble.h` on: a check above the
  include is not found.
- A bitmap of more than four colours that the app creates itself, as with
  `gbitmap_create_blank(size, GBitmapFormat8Bit)`, is not created on a
  black and white display. Check, and use `GBitmapFormat1Bit` there.

A project narrowed down to one shape or colour depth (`"rect"`, `"color"`,
`"rect~color"`) gets the define of it and the constants back.

### Laying out for both shapes

The shape is known when the window loads, so that is when the layout is
made. In the order to reach for them:

- Start from `layer_get_bounds()` in one function that places everything.
  Most of what differed between the shapes then follows from the size, and
  so does a display of a size no watch has yet. A round display is not
  180 pixels across any more.
- Content that must not be cut by the corners of a round display goes in
  `layer_get_safe_bounds()`: the bounds of the layer on a rectangular
  display, and what of them lies in the largest upright rectangle within
  a round one. Backgrounds are still drawn to the bounds.

  ```c
  const GRect bounds = layer_get_bounds(layer);
  graphics_fill_rect(ctx, bounds, 0, GCornerNone);
  const GRect area = layer_get_safe_bounds(layer);
  ```

- A single value that differs takes the macro, which reads as it did:

  ```c
  const int margin = PBL_IF_ROUND_ELSE(12, 4);
  ```

- Two designs that differ throughout are both kept, and one is taken when
  the app starts. Both are in the binary:

  ```c
  static const Layout s_rect = {.time_y = 20, .date_y = 110};
  static const Layout s_round = {.time_y = 46, .date_y = 124};

  const Layout *layout = platform_display_is_round() ? &s_round : &s_rect;
  ```

- Artwork made for a shape is a resource: a `~round` file beside the plain
  one has the same ID, and the watch is sent its own (see Resources).

An app whose two layouts cannot share a binary names the shapes:
`"targetPlatforms": ["rect", "round"]` builds one for each, and each has
`PBL_RECT` or `PBL_ROUND` again.

## Tuning for a platform

```c
#if defined(PBL_PLATFORM_EMERY) || defined(PBL_PLATFORM_GABBRO)
#define SIDEBAR_WIDTH 34
#else
#define SIDEBAR_WIDTH 30
#endif
```

This usually means "a large display" and not the platform. Say that:

```c
#define SIDEBAR_WIDTH (bounds.size.w >= 200 ? 34 : 30)
```

Where the value sizes an array, size the array for the largest case.

## Features: two ways

A watch of a class may or may not have a microphone, health or a smartstrap
port. An app has two ways to deal with that, and can mix them.

**Ask when the app runs.** One binary per class, for every watch of it.

```c
if (platform_has_feature(PlatformFeatureHealth)) {
  health_service_events_subscribe(prv_health_handler, NULL);
}
```

`PBL_IF_MICROPHONE_ELSE` and `PBL_IF_HEALTH_ELSE` do this by themselves, so
an app that only uses those has nothing to change. `PBL_IF_SMARTSTRAP_ELSE`
does not: it is its second argument unless the binary requires a smartstrap.
Code under `#if defined(PBL_HEALTH)` has to become a check like the one
above, or it is left out of the binary without a word from the compiler.
Both branches are in the binary; a check costs a call.

`platform_has_feature()` is not in the SDK of the frozen platforms. A project
that still builds for those keeps their code under `#if`:

```c
#if defined(PBL_FLEXIBLE)
  const bool has_health = platform_has_feature(PlatformFeatureHealth);
#else
  const bool has_health = PBL_IF_HEALTH_ELSE(true, false);
#endif
```

`PBL_IF_HEALTH_ELSE(true, false)` alone says the same in every binary.

**Require the feature.** A binary only for watches that have it.

```json
"targetPlatforms": ["health"]
```

That builds `any+health`. In it `PBL_HEALTH` is defined and `PBL_IF_HEALTH_ELSE` is a constant, so
feature code stays as it is and the unused branch is not shipped. A watch
without the feature is not offered the app, unless the project also builds
the plain binary:

```json
"targetPlatforms": ["health", "any"]
```

A watch then takes the binary that requires the most of what it has.

Which to pick:

| | Ask when it runs | Require |
| --- | --- | --- |
| Source changes for feature code | `#ifdef` becomes a check | None |
| Binaries | One | One per set of features, plus the plain one to reach every watch |
| Watches without the feature | Run the app | Need the plain binary, or do not get the app |
| Size | Both branches ship | Only the branch that is used |

## Resources

- A resource picks its variant by tags as before: `icon~color.png`,
  `icon~bw.png`, `icon~round.png`. The one binary comes with a resource
  pack for each kind of display those files differ for, and whatever
  installs the app sends the one for the watch: an image is in colour on a
  colour display, and `icon~round.png` is what a round display gets.
- The features a binary requires are tags too.
- A resource's own `targetPlatforms` has to say what it is for with tags. One
  that names platforms is in no flexible binary, and configuring the project
  warns about it.
- One binary has one set of resource IDs, so a resource is for every display
  the binary runs on. One with `"targetPlatforms": ["color"]` cannot be in a
  binary for both colour depths, and the build says so: give it a file for
  each kind of display, or narrow the project down.
- A size tag is a breakpoint in a flexible project: `icon~200w.png` is for
  displays at least 200 wide, `icon~260w~260h.png` for those at least 260
  both ways, and a display gets the file for the largest size that is no
  larger than it is. The untagged file is for the smallest displays.
- The build makes a resource pack for each of those sizes, and whatever
  installs the app sends the one for the watch. The binary is the same: it
  loads `RESOURCE_ID_ICON` and gets the file for its display. The binaries
  for platforms pick by the same breakpoints.
- In a project that is not flexible a size tag keeps naming one display.

## Packages

A flexible app needs its Pebble packages to be flexible too
({doc}`app_build`). A package is moved the same way as an app.

A package's resources are chosen as an app's are: its `dist.zip` has each
resource as it is for every display, and beside it what the resource is for
a kind or size of display where that is another (`resources/any/~color/`,
`resources/any/~round~200w/`). The app has it in the pack for that display.
A package built with an SDK that did not do this brings the one for the
smallest rectangular black and white display only, and has to be built
again to bring the others.

## The largest display

A flexible binary draws to displays up to 512 by 512 pixels. A larger one
shows the app in a part of itself, in a bezel or scaled, as it does an app
built for a smaller display: nobody has seen the layout on a display like
that. An app that is ready for more, or that should stay smaller, says so
with `"maxDisplay": {"width": 800, "height": 480}` in `package.json`, where
0 is no limit. A round display cannot show an app in a part of itself, so a
flexible binary is not installed on one larger than that.

## Memory

A flexible binary is given 64K for its code and heap, whatever the watch
gives. An app that needs more asks with `"appMemory"` in `package.json`, and
then only fits watches that give that much.
