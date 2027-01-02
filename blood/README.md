# 2.B

ETA 2.8.1, written again in [Blood](https://github.com/anomalyco/blood). It is a fork: 2.8.1 stays as it is, and nothing here is part of its
release, its packages or its installers.

2.8.1's C is the specification. 2.B plays with every 2.8.1 sender and receiver, because both speak the same protocol (SPEC.md of eta-protocol).

**Not for listening yet.** Blood is pre-alpha, and its authors say not to use its cryptography in production.

## Governor

The thin-client role split is built into ETA Player itself. A governor inside ETA Player decides sender and receiver cycles. It is part of a network-wide load balancing system, not only a local thin-client decision: it assigns sender and receiver roles dynamically across the network, including when more than one machine can be the server. Role allocation is fully automatic. There is no manual sender or receiver selection. Output devices stay in the right-side ETA Player menu, ETA output or direct output, and the governor's automatic assignments feed that same menu. The governor is written in Blood. There is no separate load-balancing component.

## Layout

Each unfinished part has a `STATUS.md` or `PLAN.md`: where it stands and what comes next.

Only ARM has to be supported: Apple Silicon first, then ARM Linux. A job or a test for Intel is a help where it runs, never something to wait for.

One folder, without submodules or links:

| | |
|---|---|
| `eta/` | what every part shares: packets, timeline, clock and group sync, formats, dither, crossfeed, songs sent ahead, settings, signed updates. No access to files, network or threads |
| `eta/disk/` | settings and saved state on the disk |
| `eta/decode/` | music files: FLAC, WAV, AIFF, DSF and DFF; long DSD files are loaded while they play |
| `eta/wma/` | WMA files, versions 1 and 2 |
| `rx/` | the receiver for Linux: raw Ethernet and UDP, ALSA, direct USB, several DACs, groups, pairing, songs sent ahead, updates |
| `rx/main/` | its program, `eta-rx` |
| `send/` | the sender for Linux, `eta-send`; its program is in `send/program/` |
| `library/` | ETA Player's music library: tags and covers of eight kinds of files, search, order, albums that are one, tempo, key, colours |
| `radio/` | internet radio: titles in the sound, the session snapshot, and the directory |
| `radio/fetch/` | HTTPS to Radio Browser, to a station, and to a station picture |
| `radio/decode/` | MP3, AAC and FLAC from a station's live bytes |
| `etad/`, `etad/shm/`, `etad/mac/`, `etad/xpc/` | **unfinished**: the Mac's sender service |
| `driver/`, `driver/device/` | **unfinished**: the Mac's sound driver. It has never run on a Mac |
| `player/` | **unfinished**: ETA Player without its windows: Mix, playlists, the song list, the listening log, sound to the device |
| `app/`, `app/main/` | **unfinished**: ETA Player's windows |
| `web/`, `updates/`, `dates/` | what ETA Player asks the internet: updates, release dates, and radio |
| `governor/`, `governor/lan/` | role assignment inside ETA Player: who sends, who is a thin client, and the output menu |
| `server/`, `server/main/` | the headless home server: it announces as a dedicated server and holds the session when elected |
| `remote/` | the session owner's side of the iPhone remote, and the phone's press rules |
| `oracle/` | runs 2.8.1's own C and the Blood code on the same inputs. `oracle/c/` is a copy of that C; never change it |

## Testing

Blood 0.0.30 and Clang 16 or newer, on Linux or a Mac:

```sh
cd blood
blood check && blood lint && blood test
BLOOD_CPU=generic blood build rx/main --release -o eta-rx
```

`BLOOD_CPU=generic` is for programs that others run: without it they need a processor with AVX2, which small PCs may not have.

On Linux the receiver needs `libasound2-dev`. A Mac runs everything but the receiver's tests.

The comparisons in `oracle/` want the same answer to the last bit, also from the clock's and the crossfeed's floating-point numbers.

`oracle/talk.py` lets 2.8.1's receiver and 2.B's hear the same random conversation, broken packets included, and wants the same answers and the same
log. And 2.8.1's own end-to-end test, `tests/ci_loopback.sh`, runs with 2.B's receiver in the place of its own. `.github/workflows/blood.yml` has the
commands for both.

## What differs from 2.8.1

- **Updates:** the signature check is Blood's own Ed25519. It agrees with Monocypher, which 2.8.1 uses, on every signature the tests try, but no one has
  audited it. Decide this before a receiver installs updates with it.
- **Typed numbers:** a buffer level or USB block typed as a hexadecimal number (`0x10`) is refused, and so is a crossfeed setting with letters behind
  its last number (`9.5 700 300us`). The C takes both.
- **Settings:** a value that isn't UTF-8 is ignored, with a line in the log; 2.8.1 passes it on. The file must be a real one, not `/dev/null`.
- **Crossfeed:** sound that would lose bits in the format asked for is refused, as it is without crossfeed. No sender asks for that.
- **Music files:** a WAV, AIFF or DSD file whose header claims more than DSD2048's rate is refused; no real file does. Free memory is known on Linux
  only, so elsewhere a long DSD file is loaded whole unless the program says how much there is.
- **The receiver, what is missing:** nothing of `eta-rx`. Two functions of the USB driver that only Lyte OS calls aren't here.
- **The receiver, not tried yet:** a real sound card, a real USB DAC, a real Avahi, and busy mode on a kernel that allows it.
- **Names from the network:** a byte that isn't text becomes `?` in the log, in the status and in the list of waiting senders. A waiting sender that
  never said its name has none; 2.8.1 can give it the name of the one it pushed out of the list. Card names are cut at 63 bytes, not 79.
- **An unplugged second DAC** is taken out of use first and closed then; 2.8.1 does it the other way round. A USB DAC that fails is noticed up to half a
  millisecond later.
- **A USB DAC that asks for a rate far from the one that plays** is in the log once per run of `eta-rx`. 2.8.1 can say it again after another message
  about that DAC.
- **The command line:** `-h` prints only the usage, a wrong option's message is worded differently, and `--seconds` takes plain numbers only.
- **Sound is copied once more** on its way: a packet leaves the network's buffer at once, and doesn't wait there until it is played.
- **The music library, numbers in tags:** a track number below 0 or too large counts as none, and the next one in the file is used. Sample rates and channel
  counts from 2^31 up are unknown. "0x78", "inf" and "nan" are no tempo and no year. The C takes them all, some as negative numbers.
- **The music library, sound:** tempo, key and glow are the same to the last bit only with the same mathematics functions as the C. With the system's own, the
  tempo and key of every made-up song stayed the same.
- **The music library, order:** songs with the same track number keep their order; the C doesn't promise it.
- **A FLAC file** with more than 1000 blocks of metadata is read up to there.
- **Radio titles** are whole. The C cuts them at 511 bytes.
