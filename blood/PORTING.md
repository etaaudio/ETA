# Working on 2.B

ETA plays music bit-perfect from a computer to a small receiver with a DAC, over raw Ethernet or UDP. 2.B is a fork of release 2.8.1, written again in
Blood. **2.8.1 is the specification**: the same behaviour, not a redesign. This page is for whoever ports a part of it. Read [README.md](README.md) too.

## Where things are

- 2.8.1's code: `git submodule update --init --recursive`, then `eta-receiver/`, `eta-sender/` (with `eta-protocol/`: `docs/SPEC.md` there decides about
  the wire) and `eta-player/`. Never change it.
- `blood/` is the workspace. `eta/` is the shared library: read `proto`, `timeline`, `clock`, `format`, `feed`, `conf`, `update` before you write, and use
  them. `rx/` and `send/` show what a finished part looks like.
- `etad/`, `player/`, `eta/wma/` and `app/`, with their folders in `oracle/`, may be snapshots of unfinished work. Those your task doesn't name are read only.

## Blood 0.0.30

`blood` is on PATH. Read its skill first (`~/.blood/default/share/skill/SKILL.md`, `references/language.md` and `references/traps.md`). `blood guide ffi|perf|testing|style|ui`
and `blood map --sig 'std.x.*'` work offline. Its source: `git clone --depth 1 --branch v0.0.30 https://github.com/anomalyco/blood`.
The loop: `blood check`, `blood lint` (must exit 0: advice is fine, warnings aren't), `blood test [package] [-k TEXT]`. All three are clean at the end.

- `let` is always mutable. Parameters are read borrows; write `mut b` at the call too. `x is .Some(v)`, `?`, `??`, `expr catch { E { .. } => { .. } }`.
- Arithmetic traps on overflow, shifts past the width and bounds. **A packet, a file or a clock must never be able to trap a program**: use `wrapping_*` or
  `saturating_*`, or check first, wherever a value comes from outside.
- `str` has no `[i]` (use `[u8]`); array lengths are written out; float lists need one typed element (`0.0f64`).
- C from Blood: `Ffi { symbols, links: [Link { target: "linux", .. }, Link { .. }] }`. A `Link` without `target` is for every system. C files lie inside their package, links are refused.
  `@target(os: "macos")` goes on the line before a `test`, `extern service` or item.

## True Blood

2.8.1 decides what the program does. Blood decides how it is written: this is a Blood program with 2.8.1's behaviour, not C with other words.

- Follow Blood's own style: `docs/style.md` and `docs/guide/{style,naming,ownership,effects,packages,perf}.md` in its source, or `blood guide style|naming|ownership|effects|packages|perf`.
- Its library first: `std`, then its packages (`blood pkg search`). Write your own only where neither does the job, and say so in one line.
- Enums with data, `Option` and failures in place of C's flags, magic numbers and return codes. Impossible states can't be written down.
- Access to files, network, clock and threads comes through services (`needs`), so that tests run without them; `caps` in each `package.blood` as tight as possible.
- One package per job, and one of its own wherever rights, C code or a file format begins. No `util`, `common` or `helpers`.
- C's order of functions, its names, its buffers of fixed size and its copying by hand stay behind, except where speed or the real-time path needs them.

## Rules

- **ARM only**: Apple Silicon first, then ARM Linux. Nothing has to run on Intel, on GitHub or anywhere else, and no job waits for it.
- Everything is Blood. C or Objective-C only for what Blood can't call or lay out itself, as short as it can be, each piece with its reason.
- As little code as does the job: no layers, options or helpers that nothing uses. Search `std`, `eta` and the neighbours before you write a helper.
- Packages keep no global state. A `main` is a few lines in a package of its own, so that parts can be joined into fewer programs later.
- Real-time paths never block, allocate, lock or touch files.
- Comments say why, in short plain English; `ponytail:` marks a deliberate simplification. About 140 characters a line. Exported items `pub`, the rest `priv`.
- Log lines, status JSON, settings, options and socket commands stay as in 2.8.1, byte for byte: other programs read them.
- Mac first: where the Mac and Windows differ, the Mac is the specification. Windows comes later.
- Tests are `test "..." { assert ... }` in `*_tests.blood`. Port the promises of 2.8.1's own tests. Where code can be compared with 2.8.1's on many inputs, do that,
  in `oracle/<your package>/` with its own `package.blood`, `shim.c` and `c/`. Then break your code on purpose in a few places and see that the tests notice.
- 2.B is MIT. Not ported and not copied: files under the Mozilla Public License (`eta-player/windows/dsd.h`, `eta-player/windows/stage.c`,
  `eta-player/mac/App/Crossfeed.swift`) or any other license, anything from GPL projects, anything from Diretta software.
- Nothing personal in files, commits or logs: no names, addresses, home folders, private IP or MAC addresses. Made-up music only.
- Work in slices, each finished with its tests before the next, the most used first.
