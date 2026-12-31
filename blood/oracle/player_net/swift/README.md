# 2.8.1's own answers

The `.txt` files hold what 2.8.1's Swift says to made-up input; the tests one folder up want the same from the Blood code. Made on Linux with Swift
6.0.3: each `.swift` file here is the `main.swift` of a program, together with the parts of `eta-player/mac/App/` it names. `CheckUpdate.swift` and
the others don't compile as they are without AppKit, so only the functions without windows and network were taken, unchanged.

| | with |
|---|---|
| `versions.swift` | `Versions.swift` |
| `pages.swift` | `Versions.swift`, and of `CheckUpdate.swift` `Releases` from `update` to `file`, without `first` |
| `dates.swift` | `FoundDates.swift`, and of `ReleaseDates.swift` the class `ReleaseDates` without what publishes its changes to a window; the clock is the program's own. Run it with a seed and a number of steps; a third word writes whole states in place of their hash, to find a mistake |
| `names.swift` | the same, with the stand-ins of `dates.swift`. Names with "ß" are left out: macOS sorts some of those by no rule that we found |
