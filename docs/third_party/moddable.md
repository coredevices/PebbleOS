# Moddable JS Engine

PebbleOS supports the [Moddable SDK](https://github.com/coredevices/moddable)'s XS JavaScript engine.
The Moddable integration provides a lightweight sandbox for running JavaScript applications and watchfaces on Pebble hardware.

## Building with Moddable

Moddable is enabled on the boards whose firmware configuration,
`pebble/apps/normal/boards/<board>.conf`, sets `CONFIG_MODDABLE_XS=y`. You can override this at configure time by
passing `-DCONFIG_MODDABLE_XS=y` or `-DCONFIG_MODDABLE_XS=n` to
`pbl configure`. The recovery firmware (PRF) cannot enable it.

## Installable applications

The JavaScript is stored in a resource. A small native C application bootstraps JavaScript execution by calling `moddable_createMachine`.

The JavaScript itself is a Moddable SDK **mod**, which is a precompiled collection of modules.
The modules are compiled using the `mcrun` tool in the Moddable SDK. See Moddable's [Pebble Examples repository](https://github.com/moddable-OpenSource/pebble-examples) for further details.
The Pebble resource containing the precompiled mod is currently loaded into RAM for execution; eventually, it should be executed directly from flash (this is what the Moddable SDK does on most platforms).

## Isolation

The engine runs unprivileged on the app's own stack, like the code of any other installable application.
`moddable_createMachine` is an ordinary function: a bug in native code, whether in the engine, in an FFI function or in the app, closes the app and not the watch.

The engine is code in the firmware, but all its state is the app's:

- The machine's writable globals are in the app state, and its tables are constants in flash.
- All of its memory comes from the app heap.
- Files, key-value stores, the app's name and serial number and the debugger connection go through the system calls in
  `pebble/applib/moddable/moddable_syscalls.h`. The kernel only opens files and stores that belong to the app, and closes the ones still open when the app exits.

An app can have 5 files and key-value stores open at the same time. `localStorage` is one of them.

When changing the engine or its Pebble port, keep to these rules, or the app is closed with a memory fault:

- No writable globals: add a field to the Pebble app state instead.
- No direct use of kernel functions or data: use the app library or a system call.
- System calls only accept pointers to the app's RAM, so copy constants from flash first.

## Sandbox

The JavaScript in installable applications runs inside a lightweight sandbox, which can limit access to certain JavaScript global variables and modules.

Installable applications can be either a normal application or a watchface.
The sandbox prevents watchfaces from subscribing to the Pebble hardware buttons (which is slightly redundant since PebbleOS also blocks them — but PebbleOS blocks them silently, whereas the sandbox throws an exception, which is more clear to developers).
