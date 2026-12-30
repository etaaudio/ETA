# Contributing

Thanks for helping. Read [PROVENANCE.md](PROVENANCE.md) first: the clean-room rules apply to every contribution.

## Where a change goes

ETA links to its parts, so most changes belong in one of them: [eta-protocol](https://github.com/etaaudio/eta-protocol) (the protocol, shared code), [eta-sender](https://github.com/etaaudio/eta-sender) or [eta-receiver](https://github.com/etaaudio/eta-receiver) (with `eta-tui`), [eta-player](https://github.com/etaaudio/eta-player) (ETA Player for the Mac and for Windows) or [eta-library](https://github.com/etaaudio/eta-library) (its covers and search). Here: installers, packages and the tests that need both ends.

## Build

`git clone --recurse-submodules https://github.com/etaaudio/ETA`; in an older clone: `git submodule update --init --recursive`.

| What | Command | Needs |
|---|---|---|
| Linux receiver, test sender, tools | `make -C linux` | gcc or clang, `libasound2-dev` |
| Mac plug-in, `etad`, `eta` | `make -C eta-player/mac` | Xcode or Command Line Tools |
| macOS test sender | `make -C linux eta-send-mac` | Xcode |
| `eta-tui` | `cargo build --release` in `eta-receiver/tools/eta-tui` | Rust 1.85+ |

## Test

```sh
sh tests/run.sh                                  # unit tests (SAN=undefined on a Raspberry Pi 4)
sh tests/ci_loopback.sh                          # Linux: bit-perfect loopback, no root needed
sh tests/mac.sh                                  # Mac: everything, installers included
sh tests/together.sh 'one test' 'another'        # side by side; fails unless each one says how it ended
sh tests/together.sh -c . 'one' 'another'        # each in a copy of its own, which it makes, checks and removes
sh tests/wine.sh ./test.exe                      # a Windows program on Linux, in a Wine of its own; 99: Wine itself doesn't start
powershell -ExecutionPolicy Bypass -File tests\wsl.ps1 <distribution> <list>   # the same in a Linux on a Windows PC, a command on each line of the list
```

CI runs all of these on every push and pull request ([.github/workflows/ci.yml](.github/workflows/ci.yml)). Hardware-dependent changes (ALSA, BPF, real-time) should also say what you ran by hand; see [docs/TESTING.md](docs/TESTING.md).

## Style

*   **C11**, `-Wall -Wextra -Werror`, no compiler extensions beyond what the build already uses. eta-protocol's `common/` stays dependency-free and portable.
*   **Minimal code.** Prefer the standard library and the platform before new code, and new code before new dependencies. No abstraction with one implementation, no options nobody needs yet. Mark deliberate simplifications with a `ponytail:` comment naming the limit and the upgrade path.
*   **Real-time paths** (the receiver's polling thread, the Mac sender thread and plug-in IO) never block, allocate or take locks; the receiver's polling thread makes no system calls in busy mode.
*   **Protocol changes start in eta-protocol's `docs/SPEC.md`** (and the design), then code. Wire behaviour must match the spec.
*   Non-trivial logic leaves one runnable check behind (a test in `tests/`).
*   Comments say why, not what. Keep line length reasonable (the code uses ~120).

## Pull requests

*   One topic per pull request; describe what changed, why, and how you tested it. A batch of fixes from one review may share a pull request: one commit per topic, each with its test, so each can be read and reverted on its own.
*   No contributor licence agreement and no DCO sign-off. By contributing you agree your code is licensed MIT, and changes to `docs/SPEC.md` CC BY 4.0, like the rest of the project.
*   Don't include anything you can't license that way, and don't include captures, logs or binaries from other audio-over-network products.

## Release branches

Normal work goes to `main` through pull requests, also while a release is being prepared.

*   **Cut:** at freeze, `release/<major.minor>` (for example `release/2.8`) is cut from `main`.
*   **Only fixes** go onto it, each through a pull request. New features wait on `main` for the next release.
*   **Tag:** the version tag (`v2.8.0`, later `v2.8.1`) is cut from the release branch. `release.yml` accepts a tag whose commit is on `main` or a `release/*` branch, and refuses any other.
*   **Protection:** `release/*` needs a pull request, and has to require the same checks as `main`. No force pushes, no deletions. The two lists are separate settings on GitHub: whoever renames or removes a job in `ci.yml` has both changed, as a check that no longer exists keeps every pull request from merging.
*   **Backport:** every fix also lands on `main`. When a pull request into `release/*` merges, the backport workflow opens one with the same change into `main`, or an issue if the cherry-pick conflicts; then bring it over by hand.

What the numbers mean: [docs/RELEASES.md](docs/RELEASES.md).
