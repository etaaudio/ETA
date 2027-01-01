# Build ETA at home

This file is for a person, or an agent helping them, who wants to build the flattened `BTA` tree on a home machine. The parts live in this repository as ordinary files. A clone does not need a submodule update. Building does not need an account.

`AGENTS.md` is not in this repository. This page is `agent.md`.

## Clone

```sh
git clone --branch BTA https://github.com/etaaudio/ETA.git
cd ETA
```

Stay on `BTA`. The tree is already flat: `eta-sender/`, `eta-receiver/`, `eta-player/`, `linux/`, and `blood/` are in the clone.

## Linux

Needs a C compiler (`gcc` or `clang`), `make`, and the ALSA and Avahi headers.

On Debian or Raspberry Pi OS:

```sh
sudo apt install build-essential libasound2-dev libavahi-compat-libdnssd-dev git
```

Build the receiver, the Linux sender, and the test tools:

```sh
make -C linux
```

That writes `eta-receiver/linux/eta-rx/eta-rx`, `eta-sender/linux/eta-send/eta-send`, and `tools/eta-mkfile`.

A basic run of the receiver on a simulated DAC, with no sound card:

```sh
eta-receiver/linux/eta-rx/eta-rx --no-alsa --foreground
```

With a real DAC, write a config that names the network port and the ALSA device, then run the same program. `docs/INSTALL.md` has the config keys. Stop the process with Ctrl-C.

## Mac

Needs Xcode or the Command Line Tools. Apple Silicon is the usual machine. ETA Player needs macOS 14.

Build the plug-in, `etad`, `eta`, and ETA Player:

```sh
make -C eta-player/mac
```

That writes `eta-player/mac/build/ETA Player.app`, `ETA.driver`, `etad`, and `eta`.

A basic run of the built app, without installing it for every user:

```sh
open "eta-player/mac/build/ETA Player.app"
```

To install the Mac parts from this tree (Core Audio restarts):

```sh
sudo sh eta-player/mac/dev_install.sh
eta status
```

The macOS test sender:

```sh
make -C linux eta-send-mac
```

`eta-tui` needs Rust 1.85 or newer:

```sh
cd eta-receiver/tools/eta-tui && cargo build --release --locked
```

## Blood 0.0.30

`blood/workspace.blood` pins Blood **0.0.30**. CI installs that version from Blood commit `c28f09053cb2fdabfd3bd6ee6aa8222ad3614309`. The installer checksum is `aa370ee4ec5204e7c76273840e27af55ca55a72f8171f29de323aae0ad6a2a6e`.

On Linux:

```sh
curl -fsSL -o /tmp/blood-install.sh "https://raw.githubusercontent.com/anomalyco/blood/c28f09053cb2fdabfd3bd6ee6aa8222ad3614309/tools/install/install.sh"
echo "aa370ee4ec5204e7c76273840e27af55ca55a72f8171f29de323aae0ad6a2a6e  /tmp/blood-install.sh" | sha256sum -c -
sh /tmp/blood-install.sh --version 0.0.30
export PATH="$HOME/.blood/bin:$PATH"
```

On a Mac, check the installer with `shasum -a 256 -c` in place of `sha256sum -c`.

Then, from the repository root:

```sh
cd blood
blood check && blood lint && blood test
BLOOD_CPU=generic blood build rx/main --release -o eta-rx
BLOOD_CPU=generic blood build send/program --release -o eta-send
```

`blood lint` must exit 0. Advice is fine. Warnings are not.

A basic Blood run of the Linux receiver on a simulated DAC:

```sh
./eta-rx --no-alsa --foreground
```

A Mac runs `blood check`, `blood lint`, and `blood test`. The receiver program is Linux only. On Linux the receiver build needs `libasound2-dev`.

`BLOOD_CPU=generic` is for a program other people run. Without it, Blood's default on x86 needs AVX2.
