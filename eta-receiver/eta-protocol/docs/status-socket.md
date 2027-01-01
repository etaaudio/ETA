# Status sockets (eta-rx, etad and eta-send)

Both ends serve the same line protocol on a Unix stream socket, so one client (`eta-tui`) drives either:

| Side | Socket | Who may connect |
|---|---|---|
| Receiver `eta-rx` | `/run/eta-rx/eta-rx.sock` (`--status-socket <path>` changes it) | group `eta`, mode 0660 |
| Sender `etad` (Mac) | `/var/run/eta/etad.sock` | group `admin`, mode 0660 (created by root before etad drops privileges) |
| Sender `eta-send` (Linux) | `/run/eta-send/eta-send.sock` for the service; `$XDG_RUNTIME_DIR/eta-send.sock` when run as a user (`--status-socket <path>` changes it) | group `eta`, mode 0660 (as a user: that user, 0600) |
| Sender `eta-send.exe` (Windows) | `%LOCALAPPDATA%\ETA\eta-send.sock` | the user; the per-user folder's permissions keep others out |

Every `status` reply carries `"role": "receiver"` or `"role": "sender"`.

## Protocol

*   The client connects, writes one command line ending in `\n`, and reads one line of JSON ending in `\n`. The server then closes the connection.
*   Every reply has `"ok": true` or `"ok": false` with `"error": "<text>"`.
*   Unknown commands get `{"ok": false, "error": "unknown command"}`.
*   Clients poll by reconnecting (the TUI does it about 5 times a second).

## Commands

| Command | Side | Reply |
|---|---|---|
| `status` | both | the status object for that side (below) |
| `interfaces` | sender | the network interfaces etad can send on (below) |
| `interface <name>` or `interface auto` | sender | `{"ok": true}` once switched; persisted across restarts |
| `outputs` | receiver | the playback devices (DACs) and which are in use (below) |
| `output <id> [<id> ...]` | receiver | `{"ok": true}` once switched to those devices (ids from `outputs`; up to 4, revision 1.10: they play in sync, the first leads); stops any stream, re-reads the leader's formats and sends the sender new CAPS; persisted, overriding the config's `alsa_device` |
| `latency <id> <us>` | receiver | `{"ok": true}`; that DAC's latency past its driver, −100000..100000 µs (revision 1.10), overriding `dac_latency_us`; saved. A follower DAC plays the difference to the leader's early; the leader's goes into group sync (SPEC 10.3) |
| `buffer <ms>` | receiver | `{"ok": true}` once the buffer level is set (10–500 ms, SPEC 1.4; from 1 ms in busy mode, e.g. `1.5`, SPEC 1.12); saved across restarts, overriding the config's `buffer_ms`. Senders hear it in CAPS; a running stream restarts at the new level |
| `play files <start>` then, each after a tab, the files | sender (Linux, Windows) | `{"ok": true, "count": <n>}`; plays the files (absolute paths, UTF-8; up to 200) from track `<start>` (0 = the first), replacing any queue. FLAC, WAV, AIFF, DSF and DFF, decoded by `common/eta_decode.c`. On Linux `eta-send` opens each file as the user who sent the command (the socket's peer credentials), so it can play only what that user can read. What `eta-tui play` and its file browser send. On the Mac, `eta play` starts the player instead (over XPC) |
| `play pause`, `play resume`, `play toggle`, `play next`, `play prev`, `play stop` | sender | `{"ok": true}`; controls the bit-perfect player (`eta play` on the Mac, `play files` on Linux and Windows). `prev` restarts the track if more than 3 s of it has played. Error `nothing is playing` otherwise |
| `play seek <seconds>` | sender | `{"ok": true}`; jumps to that point in the current track; a paused player resumes. On the Mac the stream restarts there; on Linux and Windows it carries on, so the jump is heard after the buffer level (50 ms by default) |
| `sender priority\|normal\|standby` | sender | `{"ok": true}`; the sender's mode (ETA Player's Sender setting, eta-tui key `s`). **normal** (the default): with no stream opening, playing or closing, eta-send's loop and etad's sender thread wake every 20 ms instead of every cycle and etad's control loop every 50 ms instead of 2 ms, so an idle sender uses almost no CPU; new sound waits up to that long to start a stream. **priority**: always at the full rate, as before 0.4.6. **standby**: closes any stream and opens none; the Mac's output shows as "ETA (standby)" in Sound settings. Saved: a restart keeps the mode. Status shows it as `sender_mode` |
| `cycle <us>` | sender | `{"ok": true}`; the send cycle, 125 µs, or 250–4,000 in steps of 250 (SPEC 1.6, 1.12), saved; a running stream restarts at it |
| `ahead on\|off` | sender (Mac) | `{"ok": true}`; whether the player sends whole songs ahead into the receiver's memory (SPEC 10.4), saved; off unless changed. It applies at once, also in the middle of a song. Where that can't be done (`ahead_why`), songs play as with `off` |
| `dsd auto\|native\|dop\|pcm` | sender | `{"ok": true}`; how DSD files go, saved, from the next track: `auto` sends native DSD when the DAC lists it at the track's rate, else PCM made from it, and never DoP. `native`, `dop` and `pcm` ask for that way, DoP where the DAC lists 24-bit PCM at the rate it needs; what the DAC doesn't list goes as PCM. That PCM has 24 bits at 88.2 or 96 kHz, or the next lower thing the DAC takes (44.1 or 48 kHz, 16 bits); a track is skipped only when the DAC takes none of these. No DAC says whether it knows DoP |
| `dither auto\|on\|off` | sender | `{"ok": true}`; saved. `auto`: only what the sender itself changes is dithered: DSD made into PCM, and crossfeed. `on`: also the float sound of other programs, where the sender rounds it to the DAC's bits. `off`: nothing is. Sound that travels bit-perfectly, native DSD and DoP are never dithered. For DSD it counts from the next track |
| `play feed off`, `play feed <dB> <Hz> <µs>` | sender | `{"ok": true}`; crossfeed for headphones, saved: each side also reaches the other ear, that many dB softer (0–200), without the highs above that frequency (0–20,000) and that much later (0–700). Hz 0: neither, as a resistor between the sides does it; `0 0 0` is mono. Native DSD and DoP pass as they are. Sound that is sent live changes at once; a song stored in the receiver is sent again from where it is heard |
| `play album-queue on\|off` | sender | `{"ok": true}`; whether a DSD file that doesn't fit in the computer's free memory (with 512 MB to spare) is loaded while it plays, about 128 MB of it at a time, from the next song on; saved; `on` unless changed. With `off`, every file is read into memory whole |
| `autoswitch on\|off` | sender | `{"ok": true}`; whether the sender moves to another receiver by itself when its own is gone (SPEC 11.5), saved; `on` unless changed |
| `rx buffer <ms>` (under 10, e.g. `1.5`, only down to `buffer_min_ms` and two send cycles), `rx output <id> [<id> ...]` | sender | `{"ok": true}` once the sender has sent SET (SPEC 7.4) to the paired receiver (Linux and Windows: `rx buffer` goes to every paired receiver, `rx output` and `rx pair` to the first); `rx output` with several ids, up to 4, plays them in sync, the first leading (revision 1.10). The receiver answers with CAPS (new `buffer_ms` / `rx_outputs`) or ERROR `BAD_SETTING` (shown in `last_error`) |
| `rx pair <device id>` | sender | `{"ok": true}` once the sender has sent SET PAIR_ID (revision 1.8) for a sender in `rx_waiting`; the receiver pairs it and sends CAPS, or ERROR `BAD_SETTING` (shown in `last_error`) |
| `rx switch <system>`, e.g. `rx switch ode-os` | sender | `{"ok": true}` once the sender has begun to ask the paired receiver (Linux and Windows: the first one) to start that system, which is on its card already (revision 1.20, SPEC 7.5); `switch` in the status says how it goes. The sender closes its own stream first. An error when `rx_other` isn't that name, or while an update runs |
| `group <receiver>,<receiver>,...` | sender | `{"ok": true}`; plays to these receivers in sync (revision 1.9, SPEC 11.4), at most 8: each a receiver `NAME` or at least 8 hex digits of its DEVICE_ID; the first leads the clock. Saved across restarts; `group` alone goes back to one receiver (the first to answer). Receivers already in the group keep their streams |
| `peers` | both | the paired device and the devices heard recently (below) |
| `pair <id>` | both | `{"ok": true}` once paired with that device (one listed by `peers`); persisted. The receiver **adds** it to its paired senders (up to 8; error when full); a sender replaces its one receiver |
| `unpair` | both | `{"ok": true}`; forgets the paired device, on the receiver **every** paired sender (sender: as `eta pair --reset`; receiver: as `eta-rx --unpair`) |
| `unpair <id>` | receiver | `{"ok": true}`; forgets just that sender (an `id` from `peers`); the others stay. If it was streaming, the stream stops. It stays out until `pair <id>`, `unpair` or a restart |

More commands (controls) will be added here. A client must check `"ok"` and show the error rather than assume a command exists.

## Receiver `status` reply

```json
{
  "ok": true,
  "version": 1,
  "role": "receiver",
  "uptime_s": 123.4,
  "state": "STREAMING",
  "name": "eta-rx",
  "mode": "auto", "realtime": true, "realtime_reason": "",
  "interface": "eth0",
  "mtu": 1500,
  "peer": { "mac": "aa:bb:cc:dd:ee:ff", "name": "Studio-Mac-mini" },
  "dac": { "name": "bcm2835 Headphones", "output": "alsa" },
  "stream": {
    "generation": 52573,
    "format": "S32_LE",
    "rate": 44100,
    "max_packet": 1500,
    "packets_per_cycle": 1,
    "played_pos": 441000,
    "committed_pos": 441882,
    "output_delay_frames": 882,
    "ring_level_frames": 1323,
    "buffered_ms": 50.0,
    "output_running": true
  },
  "net": { "packets_per_s": 2000.0, "bytes_per_s": 400000.0 },
  "counters": {
    "packets": 123456, "bytes": 24000000,
    "gaps": 0, "late": 0, "too_far": 0, "underruns": 0,
    "sw_timestamps": 0, "wrong_generation": 0, "missing_cycles": 0
  },
  "arrival_us": { "p50": 500, "p99": 510, "p999": 530, "max": 547, "count": 246000 },
  "write_us":   { "p50": 500, "p99": 500, "p999": 510, "max": 520, "count": 246000 },
  "verify": { "synced": true, "checked": 440000, "mismatches": 0, "missing": 0 }
}
```

*   `state`: `UNPAIRED`, `IDLE`, `STREAMING` or `NO_DAC`.
*   `buffer_min_ms` (both; SPEC 1.12): the smallest buffer level the receiver can do, 10 if it doesn't say. `buffer_ms` can be a fraction when it is under 10.
*   `buffer_ms` (receiver): the buffer level in use (the target `stream.buffered_ms` is held near).
*   `buffer_ms` (sender): the receiver's level from its last CAPS (50 if it sent none): the target `level_ms` is held near, and the latency the Mac's device reports.
*   `mode` (receiver): the configured mode, `busy`, `sleep` or `auto` (busy when the real-time setup is complete, otherwise sleep).
*   `realtime` (receiver): `true` while busy mode runs (the polling thread at SCHED_FIFO on `poll_cpu`).
*   `realtime_reason` (receiver): why busy mode is not running under `auto`: the first failed check, `not PREEMPT_RT`, `rt throttling on`, `poll_cpu not isolated` or `fair server`, or `SCHED_FIFO` if the thread could not be made real-time. Empty while busy mode runs and with `mode = sleep`.
*   `udp` (receiver): `true` if the IPv6 link-local UDP binding (SPEC 2.5) is listening on port 47111 next to raw Ethernet.
*   `binding` (receiver): how the paired sender talks to it, `raw` or `udp`; `null` when unpaired.
*   `senders` (receiver): every paired sender, `[{"id", "name", "active"}]`; `peer` is the active one (streaming, or the last to open). Only one streams at a time; the others are told BUSY and wait (SPEC 11).
*   `peer.id` (receiver): the sender's MAC, or `udp:[fe80::…%<interface>]` on the UDP binding (then `peer.mac` is `""`).
*   `peer`: `null` when unpaired. `name` is the sender's HELLO name, or `null` if no HELLO arrived since `eta-rx` started. A sender that notices a receiver restart re-opens without a new HELLO, so the name can stay `null` until the sender itself restarts or loses the link.
*   `dac.output`: `alsa` or `simulated` (`--no-alsa`). `dac.name` is `null` when there is no DAC.
*   `stream`: `null` unless `state` is `STREAMING`. `format` is a SPEC 5.1 name. `buffered_ms` = (ring level + output delay) ÷ rate.
*   `uptime_s`: seconds since `eta-rx` started.
*   `net`: averaged over the last second; zeros when nothing arrives.
*   `counters.packets`, `counters.bytes`: audio received since `eta-rx` started.
*   `drops` (receiver): audio packets thrown away before the ring, since `eta-rx` started, by reason: `stranger` (not from the paired sender's MAC), `no_stream` (no stream open, or after CLOSE), `bad_header`, `short` (claims more bytes than arrived).
*   Other `counters`, `arrival_us`, `write_us`: since the current stream's OPEN. They keep their last values after the stream ends, until the next OPEN.
*   `arrival_us`: spacing between the first packets of consecutive cycles since OPEN (SPEC 6.3 ARRIVAL_SUMMARY). `write_us`: spacing of the receiver's output cycles while the output runs (a cycle may write nothing when the DAC has no room). Values have 10 µs resolution.
*   `verify`: `null` unless `eta-rx` runs with `--verify`.
*   `sync` (revision 1.9): `null`, or while streaming with a lag measured `{"role": "leader"|"follower", "lag_ns", "slips", "target_ns", "error_ns"}`: the receiver's lag (SPEC 10.3, including `dac_latency_us` from its config), frames slipped since OPEN, and for a follower the leader's lag it holds (`target_ns`) and `lag_ns − target_ns` (`null` for a leader). `can_follow` (followers only) is `false` while the leader's lag leaves too little room for this DAC's latency; the follower then plays at its own lag.
*   `dacs` (receiver, revision 1.10): every DAC in use, the leader first: `[{"id", "leader", "state", "latency_us", "error_ns", "slips", "drops", "repeats", "drift_ppm", "underruns", "restarts", "sim_play"}]`. `state` is `idle`, `starting`, `playing`, `format not shared: the leader plays alone` (a follower that can't take the stream's format), or `unplugged or in use: the leader plays alone`. For a follower DAC: `error_ns`, how late it plays against the leader, latencies included (`null` until measured), its slips since OPEN, split into `drops` (it played late, so it skipped ahead) and `repeats` (early), its clock against the leader's as the lag filter sees it (`drift_ppm`, > 0: it runs slow; two free-running DACs drift apart, so slips one way at that rate are expected, while drops and repeats both climbing mean it hunts), and its underruns and restarts. A follower starts on 100 ms of silence and joins on the leader's frame once its timestamps show where it plays, so a USB DAC's varying start delay doesn't need slips to make up. `sim_play` as below, per DAC; `tests/group_offset.py --dacs` compares two of them.
*   `sim_play` (`--no-alsa` only): `{"raw_ns", "pos", "signal"}`: the wire position the simulated DAC plays at that CLOCK_MONOTONIC_RAW time, and with `--verify` the test-signal frame it is (`null` until verify syncs). `tests/group_offset.py` compares two receivers with it.
*   **Not available:** track titles and other song metadata. The protocol carries only the stream's format and the two machines' names; a Core Audio output device never sees what is playing.
*   **Compatibility:** fields are only ever added. Clients ignore fields they don't know.

## Sender `status` reply

The same keys `eta status` prints, plus `ok`, `version` and `role`:

```json
{
  "ok": true, "version": 1, "role": "sender",
  "state": "STREAMING", "interface": "en14", "interface_mode": "auto",
  "paired": true, "peer": "02:00:00:00:00:3e", "receiver": "eta-rx", "dac": "Questyle M18i Max",
  "device_format": "float", "rate": 44100, "io_running": true, "playing": false, "bit_perfect": false,
  "wire_format": "S32_LE", "max_packet": 1500, "packets_per_cycle": 1, "generation": 37032,
  "ppm": 12.6, "level_ms": 49.8,
  "gaps": 0, "late_cycles": 0, "underruns": 0, "packets": 120000, "overwrites": 0, "late_io": 0, "dropped": 0,
  "rx": { "state": 2, "output_running": true, "played_pos": 0, "output_delay": 0, "ring_level": 0,
          "gaps": 0, "late": 0, "too_far": 0, "underruns": 0, "sw_timestamps": 0, "wrong_generation": 0,
          "arrival_us": [490, 540, 620, 1390], "write_us": [490, 520, 560, 1726] }
}
```

*   `sender_mode` (senders): `normal`, `priority` or `standby`, as set with `sender`.
*   `state`: the SPEC 12.1 sender state (`DISCOVERING`, `READY`, `PROBING`, `OPENING`, `STREAMING`, `CLOSING`, `FAULT`).
*   `interface_mode`: `auto` (wired Ethernet first; Wi-Fi when no cable has a link or no wired path answers; back to the cable when it answers while nothing plays) or the interface name chosen with `interface <name>`.
*   `peer`: the receiver's MAC as a string, `""` when unpaired (the receiver's own reply uses an object or `null`).
*   `dsd` (senders): the DSD setting, `"auto"`, `"native"`, `"dop"` or `"pcm"`.
*   `album_queue` (senders): the album-queue setting, `true` or `false`.
*   `dither` (senders): the dither setting, `"auto"`, `"on"` or `"off"`.
*   `crossfeed` (senders): `"off"`, or its three numbers, such as `"6 700 280"`. While it changes the song, `player` has `"crossfeed": true`, `to_rate` and `to_bits` (what it is rounded to), and `bit_perfect` is false.
*   `cycle_us` / `cycle_setting_us` (sender): the cycle in use, and the one chosen with `cycle` (they differ when an older receiver made it fall back to 500).
*   `ahead`, `ahead_can`, `ahead_why`, `stored_s` (Mac sender): the `ahead` setting; whether songs can be sent ahead now; if not, why, such as `"the receiver can't store songs"`, else `null`; and the seconds of music the receiver has stored of songs sent ahead, 0 without. All missing: a sender from before them.
*   `stream.cycle_us` (receiver): the cycle the sender opened the stream with; arrival spacing is judged against it.
*   `rx_outputs` (senders; Linux and Windows: the first receiver's): the receiver's playback devices from its CAPS (SPEC 1.5): `[{"id": "hw:CARD=E2,DEV=0", "name": "Eitr 2", "current": true, "leader": true}, ...]`; `current` marks every device in use, `leader` the one that leads (revision 1.10); empty for receivers before 1.5.
*   `rx_system`, `rx_version` (the Mac's sender): the paired receiver's system and version from its CAPS (revision 1.17), e.g. `"beta-os"` and `"1.2.0"`; empty for a receiver that can't be updated over the network.
*   `update` (the Mac's sender): the update file sent since the sender started, or null: `{"state": "sending", "system": "beta-os", "version": "1.3.0", "percent": 40, "error": null}`. `state` is `asking`, `sending`, `writing`, `restarting`, `keeping`, then `done` or `failed` with the reason in `error`. It starts over XPC, which hands over the open file (`eta rx update <file>`, ETA Player); until it ends every command but `status`, `peers` and `interfaces` is refused.
*   `rx_other` (senders; Linux and Windows: the first receiver's): the name of another system on the paired receiver's card that `rx switch` can start, from its latest CAPS (OTHER_SYSTEM, revision 1.20), e.g. `"ode-os"`; `""` when there is none. Missing: a sender from before it.
*   `rx_no_way_back` (senders; Linux and Windows: the first receiver's): `true` when the receiver's latest CAPS says that the other system on its card had its one start and didn't stay (NO_WAY_BACK, revision 1.20), else `false`. A player warns with it before it switches or sends a file with another system; nothing is refused for it. Missing: a sender from before it.
*   `switch` (senders): the switch that `rx switch` began, or null: `{"state": "restarting", "system": "ode-os", "error": null}`. `state` is `asking`, `restarting`, then `done` or `failed` with the reason in `error`. `done`: the other system answers, as another receiver with its own `DEVICE_ID` and name, and the sender now plays to that one. No answer doesn't mean that the other system didn't start: it may be up with ETA switched off. Missing: a sender from before it.
*   `rx_waiting` (senders): senders waiting to pair with the receiver, from its CAPS (revision 1.8): `[{"id": "<DEVICE_ID hex>", "name": "ETA on Living Room PC"}]`; `rx pair <id>` lets one in. Empty for receivers before 1.8.
*   `player` (senders): `null`, or while the player has a queue (`eta play` on the Mac, `play files` on Linux and Windows) `{"state": "playing"|"paused", "track": "<file name>", "index": 2, "count": 12, "format": "S24_3", "rate": 96000, "dsd_rate": 0, "dop": false, "position_s": 61.2, "duration_s": 245.0, "bit_perfect": true}`. With songs sent ahead `state` can also be `"pausing"`: paused here, but the receiver hasn't answered for over a second and may play on. `position_s` follows what has been sent, so it leads the DAC by the buffer level; with songs sent ahead it is what the DAC plays. For a DSD file (beta), `dsd_rate` is its DSD rate (11289600 for DSD256) and `dop` says it goes as DoP; `format` and `rate` are then what travels (DoP: 24-bit PCM at the DSD rate / 16; native: `DSD` at the rate / 32; made into PCM: that PCM, with `dop` and `bit_perfect` false). Linux and Windows also say `"state": "loading"` while the track due is read into memory, and add `"error"` once a track was skipped (`"skipped <file>: <why>"`, such as a file that isn't stereo or a format the DAC doesn't take).
*   `last_error` (optional string): the last problem worth showing, such as a receiver's `NOT_PAIRED`. Absent when there is none; cleared by the next CAPS from the receiver.
*   `switched_from` (optional string or `null`): the name of the receiver that was gone when the sender switched by itself to the one in `receiver` (SPEC 11.5). There for 10 minutes, or until the user pairs or unpairs.
*   `auto_switch` (optional boolean): the `autoswitch` setting. Missing: a sender from before it.
*   `notice` (optional string or `null`): one line about what the sender did by itself, such as `Using ETA's default settings: 20 ms, 0.5 ms` (SPEC 11.7) or, on the Mac, `Skipped a song: the DAC can't play 192 kHz`. There for 10 minutes.
*   `rx`: the receiver's last STATUS. `state` is the numeric SPEC STATE (0 UNPAIRED, 1 IDLE, 2 STREAMING, 3 NO_DAC). `arrival_us` / `write_us` are `[p50, p99, p99.9, max]`.
*   No `uptime_s` on the sender (yet).
*   `group` (revision 1.9): `null` with one receiver; else every member in the order given, `[{"select", "id", "name", "dac", "state", "role": "leader"|"follower"|"waiting", "lag_ms", "sync_error_us", "slips", "gaps", "underruns", "last_error"}]`. `select` is what `group` named; `id` the receiver's DEVICE_ID hex (or address), `null` until it answers. `sync_error_us` is a follower's lag minus the leader's (0 for the leader), `null` while either hasn't reported one (a receiver before 1.9 never does). A member that doesn't answer has `last_error` `not answering`; after a minute it leaves the list (SPEC 11.6). The top-level fields describe the leader, or the first member that answers.

## Sender `interfaces` reply

```json
{
  "ok": true, "mode": "auto",
  "interfaces": [
    { "name": "en14", "kind": "ethernet", "label": "USB 10/100/1000 LAN", "mtu": 1500, "link": true, "selected": true },
    { "name": "en0",  "kind": "wifi",     "label": "Wi-Fi",               "mtu": 1500, "link": true, "selected": false }
  ]
}
```

*   `mode`: what was chosen (`auto` or a name). `selected`: the interface actually in use (pinned) now; with `auto` before a receiver answers, none is selected.
*   `kind`: `ethernet` or `wifi`. `auto` uses `wifi` only when no wired path works; choosing it explicitly is allowed. Either way Wi-Fi is **experimental**: ETA v1 is designed for a cable (500 µs cycle, 50 ms buffer, no retransmission), so expect higher jitter and dropouts.
*   **Pairing follows MAC addresses**, and each interface has its own. After switching, the receiver may answer `NOT_PAIRED`; `status` then shows it in `state`/`rx`, and the receiver needs `eta-rx --unpair` (and the sender `unpair`).

## `peers` reply (both sides)

```json
{
  "ok": true,
  "paired": { "id": "02:00:00:00:00:d0", "mac": "02:00:00:00:00:d0", "name": "Studio-Mac.local" },
  "seen": [
    { "id": "02:00:00:00:00:d0", "mac": "02:00:00:00:00:d0", "name": "Studio-Mac.local", "detail": "",
      "status": "paired", "last_seen_s": 0.1 },
    { "id": "3c:06:30:aa:bb:cc", "mac": "3c:06:30:aa:bb:cc", "name": "Studio-Mac-mini", "detail": "",
      "status": "refused", "last_seen_s": 4.2 }
  ]
}
```

*   `paired`: `null` when unpaired. On the receiver, the active sender (streaming, or the last to open).
*   `group` (sender, revision 1.9): the paired members of the group, `[{"id", "name"}]`; receivers in `seen` that aren't members can be added with `group`.
*   `paired_all`, `max_paired` (receiver): every paired sender, `[{"id", "mac", "name", "active"}]`, and the limit (8).
*   `seen`: devices heard in the last 60 s, newest first, at most 16. A receiver lists senders that sent HELLO (including ones it answered `NOT_PAIRED`); a sender lists receivers that sent CAPS or `ERROR NOT_PAIRED`, and for 10 minutes one it switched off, with the status `not answering` (SPEC 11.6).
*   `id`: **today the address**: a MAC on raw Ethernet, or `udp:[fe80::…%<interface>]` (link-local address and interface) on the UDP binding, where `mac` is `""`. With key-based pairing it becomes the public-key fingerprint (`SHA256:...`). Clients must treat it as an opaque string, display it, and pass it back unchanged to `pair <id>`.
*   `name`: the HELLO/CAPS `NAME`, `""` if unknown (e.g. a receiver that only answered `NOT_PAIRED`). `detail`: a receiver's DAC name on the sender side, else `""`.
*   `status`: `paired`, `available` (would accept pairing: an unpaired receiver's CAPS, or on a receiver any sender not yet paired while fewer than 8 are) or `refused` (paired to someone else; on a receiver, the paired list is full).
*   `pair <id>`: the receiver adds that sender to its paired senders and sends it CAPS at once; the sender pairs with that receiver, pins the interface it was heard on and starts over at DISCOVERING. Pairing a device that is itself paired elsewhere still needs `unpair` on that device.

## Receiver `outputs` reply

```json
{
  "ok": true, "current": "hw:CARD=Max,DEV=0", "in_use": ["hw:CARD=Max,DEV=0", "hw:CARD=E2,DEV=0"], "dac": "M18i Max",
  "outputs": [
    { "id": "hw:CARD=Headphones,DEV=0", "name": "bcm2835 Headphones", "card": 0, "current": false, "leader": false, "latency_us": 0 },
    { "id": "hw:CARD=E2,DEV=0",         "name": "Eitr 2",             "card": 3, "current": true,  "leader": false, "latency_us": 0 },
    { "id": "hw:CARD=Max,DEV=0",        "name": "M18i Max",           "card": 4, "current": true,  "leader": true,  "latency_us": 0 }
  ]
}
```

*   `id`: an ALSA device name that stays the same across reboots and replugging (card numbers do not). Pass it unchanged to `output <id>`.
*   `current`: in use (`current` at the top is the leader's configured or chosen name as given; `in_use` lists them all, the leader first). `leader` (revision 1.10): the DAC the sender's clock follows; the others are held to it. `latency_us`: its latency setting (`latency`).
*   `output <id>` on a device that is busy or offers no usable format replies `ok: false` but keeps the choice; the receiver retries it every second (NO_DAC) and announces it with CAPS once it opens.
