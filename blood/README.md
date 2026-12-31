# 2.B

ETA 2.8.1, written again in [Blood](https://github.com/anomalyco/blood). It is a fork: 2.8.1 stays as it is, and nothing here is part of its
release, its packages or its installers.

2.8.1's C is the specification. 2.B plays with every 2.8.1 sender and receiver, because both speak the same protocol (SPEC.md of eta-protocol).

**Not for listening yet.** Blood is pre-alpha, and its authors say not to use its cryptography in production.

## Layout

One folder, without submodules or links:

| | |
|---|---|
| `eta/` | what every part shares: packets, timeline, clock and group sync, formats, dither, crossfeed, songs sent ahead, settings, signed updates. No access to files, network or threads |
| `eta/disk/` | settings and saved state on the disk |
| `eta/decode/` | music files: FLAC, WAV, AIFF, DSF and DFF; long DSD files are loaded while they play |
| `oracle/` | runs 2.8.1's own C and the Blood code on the same inputs. `oracle/c/` is a copy of that C; never change it |

## Testing

Blood 0.0.28 and Clang 16 or newer, on Linux or a Mac:

```sh
cd blood
blood check && blood lint && blood test
```

The comparisons in `oracle/` want the same answer to the last bit, also from the clock's and the crossfeed's floating-point numbers.

## What differs from 2.8.1

- **Updates:** the signature check is Blood's own Ed25519. It agrees with Monocypher, which 2.8.1 uses, on every signature the tests try, but no one has
  audited it. Decide this before a receiver installs updates with it.
- **Typed numbers:** a buffer level or USB block typed as a hexadecimal number (`0x10`) is refused, and so is a crossfeed setting with letters behind
  its last number (`9.5 700 300us`). The C takes both.
- **Settings:** a value that isn't UTF-8 is ignored, with a line in the log; 2.8.1 passes it on. The file must be a real one, not `/dev/null`.
- **Crossfeed:** sound that would lose bits in the format asked for is refused, as it is without crossfeed. No sender asks for that.
- **Music files:** a WAV, AIFF or DSD file whose header claims more than DSD2048's rate is refused; no real file does. Free memory is known on Linux
  only, so elsewhere a long DSD file is loaded whole unless the program says how much there is.
