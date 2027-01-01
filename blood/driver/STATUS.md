# The Mac's sound driver: paused, unfinished

**Can it be Blood? Yes.** On Blood 0.0.30 the loaded library ticks: Apple's stack-block class is looked up with `dlsym`, because naming that symbol made the compiler emit a trap stub. On this Mac the dylib loads, `ETA_Create`, `QueryInterface`, `Initialize` and `HasProperty` answer, and `driver/bundle.sh` makes an ad-hoc signed `ETA.driver`. Core Audio loaded that bundle as `Core Audio Driver (ETA.driver)`. Sound through it is still untried.

## What was found out about a Blood 0.0.28 library in another process

Tested on Linux with a small library loaded by a C program; the Mac's build was only cross-linked (stub SDK, no Apple files) and read.

- Loading: no code of Blood's runs, no thread starts, no signal handler or alternate stack changes. The Mac's file has no initializer section.
- A trap in a normal entry ends that call, which returns 0; the process lives. A trap in a `signal_safe` entry ends the process.
- A normal entry uses thread-local storage: 1 allocation at each thread's first call. A `signal_safe` one uses none. So the real-time functions are
  `signal_safe` and must not trap; `oracle/driver/reach.py` checks that in the machine code.
- Unloading while a thread lives that used Blood's allocator crashes when that thread ends (seen on Linux). The driver's own code doesn't use it.

## Where it is

Ported: all of ETADriver.c. `driver` is the library, `driver.device` its rules without any C. No C is left in the driver itself.

`oracle/driver/library.sh [seeds]` (Linux x86-64, Clang/LLVM 18) passed here with 64 seeds on Blood 0.0.30: 2.8.1's test_driver.c against the loaded library, random calls
to both drivers (also with broken memory, and etad ending and coming back), three threads at once, and the machine code for Linux and arm64.
`blood check`, `blood lint` and `blood test` pass for both packages. 38 mistakes planted on purpose were all noticed; that was before the split into
two packages. They were made in copies, none is in this tree.

Only test_driver.c is about this driver: test_drv_clock, test_drv_lost and test_drv_point test the Windows one, and were not run.

The traps that are still in the real-time code are listed in reach.py with why they can't happen: address sums in `etad.shm`, and `uint`'s division.

## Differences from 2.8.1

- macOS: 2.8.1 is built for 13.0. Blood goes down to 14.4 at the lowest, and to 15.0 unless `MACOSX_DEPLOYMENT_TARGET` says so. Not decided.
- If the head of the shared memory (magic, layout, size) breaks after the driver has it, the driver leaves that memory alone; the C goes on.
- Each `ETA_Create` gives a new driver, the C always the same one. The host is expected to call it once.
- Fixed strings are new CFStrings each time, not constants. Numbers for which C's conversion is undefined saturate.

## What comes next

- Needs a Mac: real XPC from the loaded driver to a Blood `etad`, unloading, sound.
- Bundle: `Info.plist` (minimum 15.0, Blood's default floor) and `bundle.sh`. The executable is Blood's dylib named ETA; Core Audio loads it. Sound through it still needs etad's XPC attach.
- `etad.shm` could read the offer itself (`offered` in watch.blood) and add addresses with `wrapping_add`; then reach.py needs fewer exceptions.
- `blood build` in the whole workspace fails, because the unfinished `oracle/etad` doesn't load; library.sh builds in a workspace of its own.
- Run the planted mistakes again after the split. README.md doesn't mention the driver yet.
