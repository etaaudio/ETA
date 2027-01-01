# ETA (aEther Transport Audio) Protocol, Version 1

*   **Status:** Approved by the owner on 2026-12-03. Milestone 1 protocol code may now be written against it.
*   **Date:** 2026-12-03
*   **Revision 1.1 (2026-12-08):** the IPv6 link-local UDP binding (Section 2.5) becomes a normative, optional binding; "address" in pairing rules covers both bindings. No change to packet formats.
*   **Revision 1.2 (2026-12-09):** a receiver MAY pair with up to 8 senders (Section 11); only one streams at a time, and an OPEN from another paired sender during a stream gets the new ERROR `BUSY` (`0x0007`). No change to packet formats; a revision 1.1 sender treats BUSY like any unknown error.
*   **Revision 1.3 (2026-12-09):** devices carry a permanent DEVICE_ID (tag `0x19`) in HELLO and CAPS, and pairing follows it instead of the address, so a paired peer can move between interfaces and bindings (Section 11.1). Receivers MAY announce themselves with DNS-SD (Section 2.6). A sender MAY fail over to another path to its paired receiver (Section 11.2; off by default). Packets without DEVICE_ID still work as in revision 1.2.
*   **Revision 1.4 (2026-12-09):** the receiver chooses the buffer level (10–500 ms) and says so in CAPS with BUFFER_MS (tag `0x1A`); it starts playback at that level and the sender aims for it (Sections 8.1, 10.2). Without BUFFER_MS the level is 50 ms, as before.
*   **Revision 1.5 (2026-12-09):** a receiver MAY list its playback devices in CAPS (OUTPUTS, tag `0x1B`), and a paired sender MAY change the receiver's buffer level or device with SET (type `0x17`; Section 7.4). A receiver that doesn't support SET ignores it.
*   **Revision 1.6 (2026-12-09):** the cycle is the sender's choice, 250–4,000 µs in steps of 250 (OPEN CYCLE_US; Sections 4.2, 8.2). A receiver before 1.6 answers anything but 500 with ERROR `BAD_PACKET_SIZE`; the sender then uses 500 for that receiver.
*   **Revision 1.7 (2026-12-09):** switching between paired senders. A sender whose audio has just started MAY mark its OPEN with TAKEOVER (tag `0x1D`); the receiver then ends the current stream, tells that sender with the new ERROR `TAKEN_OVER` (`0x0009`) and accepts the new one (Section 11). A sender that only sends digital silence SHOULD close its stream (Section 4.2). A receiver before 1.7 ignores the tag and answers BUSY as before; a sender before 1.7 treats TAKEN_OVER as an unknown error.
*   **Revision 1.8 (2026-12-14):** pairing without the receiver's console (Section 11.3). A sender MAY send HOST_ID (tag `0x1E`) in HELLO; a new sender with the HOST_ID of a paired peer is paired on its own. A receiver MAY list senders waiting to pair in CAPS (WAITING, tag `0x22`), and a paired sender MAY pair one with SET PAIR_ID (tag `0x1F`). Earlier devices ignore the new tags; pairing then works as in revision 1.7.
*   **Revision 1.9 (2026-12-15):** groups: one sender plays one stream to several receivers that play in sync (Sections 10.3, 11.4). A receiver reports its lag in STATUS (SYNC_LAG, tag `0x23`); the sender tells the others to hold the first receiver's lag with the new message SYNC (type `0x18`, TARGET_LAG, tag `0x24`). A receiver before 1.9 drops SYNC as an unknown type and plays the group's stream unsynced; nothing changes for one receiver.
*   **Revision 1.10 (2026-12-15):** several DACs on one receiver (Section 10.1). A receiver MAY play a stream to up to 4 playback devices at once; the first leads, and every STATUS value comes from it. OUTPUTS flags gain bit 1 (the leader), and SET MAY carry OUTPUT_ID up to 4 times, in order, the first to lead (Section 7.4). A receiver before 1.10 uses the last OUTPUT_ID and plays that device alone; a sender before 1.10 sees several devices marked in use.
*   **Revision 1.11 (2026-12-22):** a sender follows a receiver that was set up again and has a new DEVICE_ID, when the same NAME answers at the same address (Section 11.1). Nothing on the wire changes.
*   **Revision 1.12 (2026-12-23):** buffer levels under 10 ms. CAPS carries BUFFER_US (tag `0x25`): the level and the smallest the receiver can do, in µs; SET may ask for one. Beside a level under 10 ms, BUFFER_MS says 10, which is what an earlier sender then holds. The smallest is what the receiver can play from, not a promise that a given sender and network keep it filled. The cycle may also be 125 µs (OPEN CYCLE_US): a receiver that doesn't take it answers as for revision 1.6. A receiver MAY pair every sender that says HELLO, up to its limit (Section 11.3); eta-rx does unless `pair_all = off`.
*   **Revision 1.13 (2026-12-23):** the USB block. A receiver that drives its USB DAC itself MAY say in CAPS, with BLOCK_US (tag `0x26`), how much sound it hands to the USB controller at a time, and SET may ask for another size or for automatic (Section 7.4). It is a setting for tests: it changes how the receiver works, not the sound, and an earlier sender or receiver ignores it.
*   **Revision 1.14 (2026-12-24):** a sender switches by itself to another receiver when its own is gone (Section 11.5). Nothing on the wire changes.
*   **Revision 1.15 (2026-12-24):** a sender switches within seconds to a receiver turned on after its own went (Section 11.5), switches off a group member that stopped answering (Section 11.6), and tries the default settings when the first stream to a new receiver fails (Section 11.7). Nothing on the wire changes.
*   **Revision 1.16:** receivers that are turned on join the music that plays (Section 11.8); a follower's output starts on TARGET_LAG with its DAC queue counted once (Section 10.3). No new packets.
*   **Revision 1.17 (2026-12-24):** a sender can send a receiver a signed update file (Section 7.5): the messages UPDATE (type `0x19`) and UPDATE_STATE (`0x1A`), tags `0x27`–`0x2C`, and SYSTEM in CAPS. Optional for both sides; without SYSTEM nothing changes. A receiver before 1.17 drops UPDATE as an unknown type. Revision 1.16 is set aside for a change not merged yet.
*   **Revision 1.18 (2026-12-25):** USB blocks of 5 and 10 ms. A receiver that takes blocks over 2 ms says the largest in CAPS, with BLOCK_MAX_US (tag `0x2D`); 5000 and 10000 µs, up to that, are then values of BLOCK_US too (Section 7.4). An earlier sender ignores it, and an earlier receiver is never asked.
*   **Revision 1.19 (2026-12-25):** songs sent ahead (Section 10.4): a sender that plays files may send them faster than they are played, and the receiver stores them and asks for lost packets again. NACK (type `0x21`) and tags `0x2E`–`0x31`. Optional for both sides: without AHEAD_BYTES in CAPS nothing changes, and a receiver never sends NACK or ARRIVED_TO unless the sender asked with AHEAD_FRAMES.
*   **Revision 1.20 (2026-12-29):** a sender can ask a receiver to start another system that is already on its card (Section 7.5): OTHER_SYSTEM (tag `0x33`) in CAPS and UPDATE, and step 5, switch, of UPDATE_STEP. NO_WAY_BACK (tag `0x32`) in CAPS says that such a system was started once and didn't stay. Optional for both sides: an earlier sender skips the tags, and an earlier receiver is never asked.
*   **License:** CC BY 4.0 (see `docs/LICENSE-SPEC`)
*   **Design document:** `docs/designs/eta_design.md` (revision 3). Where the two disagree on wire behavior, this document wins.

## 1. Introduction

ETA (ETA) carries stereo audio from one sender (an Apple Silicon Mac) to one receiver (a Linux computer driving a DAC) over one direct Ethernet cable.

*   **What travels:** audio packets go out on a fixed cycle, 500 µs by default (125 µs to 4 ms, the sender's choice).
*   **Who sets the speed:** the receiver reports how far the DAC has played, and the sender adjusts its rate so the DAC's clock sets the speed.
*   **What arrives:** samples reach the DAC unchanged.

### 1.1 What this document covers

*   **Covered:** what goes on the wire, and the behavior each side must follow to interoperate.
*   **Not covered:** how either side is built (macOS drivers, Linux threads, ALSA usage). See the design document.

### 1.2 Requirement words

The words MUST, MUST NOT, SHOULD, SHOULD NOT and MAY are used as defined in RFC 2119.

*   **Sender:** the side that sends audio.
*   **Receiver:** the side that plays it.
*   **Implementation:** either side.

### 1.3 Terms

| Term | Meaning |
|---|---|
| **Audio frame** | One sample for each of the two channels. For native DSD, one 32-bit DSD word for each channel. |
| **Cycle** | A fixed period, 500 µs unless the sender chose another (125–4,000 µs). The sender sends a fixed number of audio packets every cycle. |
| **Wire position** | A 64-bit count of audio frames since the stream opened. The first frame of a stream is position 0. |
| **Stream** | The audio sent between one OPEN and the next CLOSE or OPEN. |
| **Generation** | A 16-bit stream identifier chosen by the sender for each stream. |
| **Epoch** | A 16-bit value each side picks at random when its process starts. A changed epoch means that side restarted. |
| **ETA packet** | The bytes after the Ethernet header: a ETA header plus its payload. |
| **`max_packet`** | The largest ETA packet allowed in a stream. |
| **Group** | Receivers one sender plays the same audio to, each with its own stream (Section 11.4, revision 1.9). The first that streams is the **leader**; the others are **followers**. |
| **Lag** | How long after a cycle-start packet arrives its first frame leaves the DAC, as the receiver measures it (Section 10.3). |
| **Paired peer** | The one address an implementation exchanges messages with after pairing: a MAC address on raw Ethernet, or a link-local IPv6 address and interface on the UDP binding (Section 2.5). |

### 1.4 Byte order and encoding

*   All multi-byte integers in ETA headers and TLV values are **little-endian**.
*   Text values are **UTF-8**, not null-terminated. Their length is the TLV length.
*   Audio samples use the byte order of their format (Section 5).

## 2. Transport binding: raw Ethernet

### 2.1 Frames

*   **EtherType:** every ETA packet travels in an Ethernet II frame with EtherType `0x88B5`. This is the IEEE value reserved for local experiments, and it changes to a registered value before version 1.0 of this document. Implementations SHOULD make it a build-time constant, and receivers MAY accept a list of values.
*   **Identifying ETA packets:** receivers MUST identify ETA packets by the magic bytes (Section 3), not by EtherType alone, because other experimental protocols may use `0x88B5`.
*   **VLAN tags:** frames MUST NOT carry them.

### 2.2 Addressing

*   **HELLO:** sent to the broadcast address `ff:ff:ff:ff:ff:ff`.
*   **Every other message:** sent to the unicast MAC address of the peer. A receiver learns the sender's address from HELLO. A sender learns the receiver's address from CAPS.
*   **Interfaces:** a sender MAY send HELLO on more than one interface. Once it receives CAPS on one interface, it MUST use only that interface for that peer.

### 2.3 Short frames and length

*   **Padding:** Ethernet pads frames to a 46-byte payload. A ETA packet shorter than 46 bytes therefore arrives with trailing zero bytes.
*   **Finding the real length:** receivers MUST work out a packet's length from its header and ignore any bytes beyond it.
    *   For audio packets: 24 + frame count × bytes per frame (Section 5).
    *   For control packets: 8 + the length field.

### 2.4 Packet size

*   `max_packet` MUST NOT exceed the smaller of the two sides' interface MTUs, and MUST NOT exceed 8,960 bytes.
*   A sender MUST treat a MAX_PACKET below 1,232 bytes (IPv6's smallest link, 1,280, less 48) as 1,232.
*   It is agreed with PROBE (Section 8.3) before each first OPEN on a link.
*   Control packets MUST NOT exceed 1,500 bytes, except PROBE, which is padded to the size under test.

### 2.5 Optional binding: IPv6 link-local UDP

ETA packets MAY also be carried as UDP datagrams over IPv6 link-local addresses, for hosts that can't send raw Ethernet frames (for example, Windows without a capture driver) and for networks that bridge IP more reliably than unusual EtherTypes. Implementations MAY support this binding. A receiver that supports it MUST listen on both bindings at once.

*   **Payload:** the UDP payload is exactly one ETA packet: the same magic, version, types and layouts as on raw Ethernet. Section 2.3's length rule applies; there is no padding to remove.
*   **Port:** receivers listen on UDP port 47111 (until a port is registered, Section 15). Senders MAY send from any source port. Every message to a sender goes to the address and port its most recent packet came from.
*   **Addressing:**
    *   **HELLO:** sent to the all-nodes group `ff02::1`, port 47111, on the chosen interface, with a hop limit of 1.
    *   **Every other message:** unicast to the peer's link-local address (`fe80::/10`) with the interface's scope id. Packets from other source addresses MUST be dropped silently.
*   **Packet size:** `max_packet` MUST NOT exceed the smaller interface MTU minus 48 bytes (40 for IPv6, 8 for UDP), and MUST NOT exceed 8,960 bytes. CAPS `MAX_PACKET` from a receiver on this binding already has the 48 bytes taken off. PROBE sizes are ETA packet sizes, as on raw Ethernet.
*   **Fragmentation:** packets MUST be sent with fragmentation disabled (for example `IPV6_DONTFRAG`), so PROBE finds the real limit.
*   **Peer identity:** on this binding the address that pairing remembers (Section 11) is the peer's link-local IPv6 address and interface; the source port is not part of it.
*   **One binding at a time per peer:** a receiver answers each peer on the binding and address it last heard a valid HELLO on (Section 11.1), and accepts that peer's other messages only there. A sender MUST NOT send to one receiver on two bindings at once.
*   **Timing (informative):** IP stacks add syscalls and, on some systems, queuing that raw Ethernet avoids. Arrival spacing on this binding is not held to the reference receiver's raw-Ethernet timing goal.

### 2.6 Optional: discovery with DNS-SD

A receiver MAY announce itself with multicast DNS (RFC 6762) and DNS Service Discovery (RFC 6763), the protocols behind Apple's Bonjour (`mDNSResponder`), Avahi and Windows' DNS-SD API. Announcing does not replace HELLO: senders still find receivers with HELLO, and on raw Ethernet that is the only way. DNS-SD lets a sender, and tools such as `eta-tui`, see receivers by name and device on every interface before sending anything, and find a paired receiver again after it moves (Section 11.1).

*   **Service type:** `_eta._udp`, in the `local.` domain.
*   **Instance name:** the receiver's NAME (as in CAPS). On a name conflict the usual DNS-SD renaming applies; clients MUST identify a receiver by `id`, never by instance name.
*   **Port:** the UDP binding port (47111), whether or not the receiver listens on that binding. A receiver without the UDP binding sets TXT `udp=0`.
*   **TXT record** (RFC 6763 Section 6, `key=value`; unknown keys ignored):

| Key | Value |
|---|---|
| `txtvers` | `1` |
| `id` | the receiver's DEVICE_ID as lowercase hex |
| `v` | the protocol versions it supports, comma-separated (`1`) |
| `udp` | `1` if it listens on the UDP binding, `0` if not |
| `raw` | `1` if it listens on raw Ethernet on that interface, `0` if not |

*   **Interfaces:** the receiver announces on every interface it listens on. A sender learns from which interface each answer came; an AAAA record on that interface gives the address for the UDP binding.
*   **Sender use:** a sender SHOULD browse while it has no live peer. For its paired receiver (matching `id`) it sends HELLO unicast to each discovered address in its path order (Section 11.2) instead of waiting for a broadcast answer. It MAY list unpaired receivers to the user. A sender MUST NOT pair from an announcement alone: pairing still happens on CAPS (Section 11).
*   **Security:** announcements are unauthenticated, like everything in version 1 (Section 14).

## 3. Common header fields

Every ETA packet begins with these four bytes:

| Offset | Size | Field | Value |
|---|---|---|---|
| 0 | 2 | magic | `0x57 0x46` ("WF") |
| 2 | 1 | version | protocol version; `1` for this document |
| 3 | 1 | type | message type (Section 7) |

**Rules:**

*   **Wrong magic:** packets with the wrong magic MUST be dropped silently.
*   **Wrong version:** before a version is agreed, a packet with a version the implementation doesn't support MUST be handled as in Section 9. After agreement, a packet with any other version MUST be dropped and counted.
*   **Unknown type:** packets with an unknown type MUST be dropped and counted.
*   **Reserved type:** type `0x00` is reserved and MUST NOT be sent.

## 4. Audio packets

### 4.1 Layout

| Offset | Size | Field | Rules |
|---|---|---|---|
| 0 | 2 | magic | `0x57 0x46` |
| 2 | 1 | version | the agreed version |
| 3 | 1 | type | `0x01` |
| 4 | 2 | generation | the generation of the current stream |
| 6 | 2 | frame count | number of audio frames in this packet; MAY be 0 |
| 8 | 4 | sequence | 0 for the first packet after OPEN_OK, then +1 per packet, wrapping from 2³²−1 to 0 |
| 12 | 4 | flags | bit 0: this is the first packet of its cycle. Bits 1–31 are reserved: sent as 0, ignored on receipt. |
| 16 | 8 | position | wire position of the first frame in this packet. For a zero-frame packet, the position the next frame will have. |
| 24 | … | samples | `frame count` × bytes-per-frame bytes, interleaved left then right, in the stream's format |

### 4.2 Sender rules

*   **Cycle:** a sender MUST send exactly `packets_per_cycle` audio packets in every cycle of a stream, the value it sent in OPEN. It MUST set flag bit 0 on the first packet of each cycle and on no other.
*   **Packet size:** an audio packet MUST NOT exceed `max_packet` bytes.
*   **Positions:** within a stream, positions MUST increase with no gaps and no overlaps. Each packet's position equals the previous packet's position plus the previous packet's frame count.
    *   **Exception:** if the sender skips audio it could not read in time, it MUST advance the position by the frames skipped. The receiver then sees a gap and plays silence.
*   **Splitting a cycle:** when a cycle's frames don't divide evenly between packets, earlier packets carry the extra frame.
*   **When to start:** a sender MUST NOT send audio for a generation before receiving OPEN_OK for it.
*   **Cycle timing (informative):** the cycle is measured on the sender's clock, with deadlines at `start + n × cycle`. A sender that wakes late SHOULD send one cycle's packets carrying all frames due, and SHOULD NOT send several cycles back to back.

### 4.3 Receiver rules

*   **Drop and count** an audio packet when it:
    *   comes from an address other than the paired peer's
    *   carries a generation other than the current stream's
    *   claims a length (Section 2.3) larger than the bytes received
*   **Position decides placement:** a receiver MUST place samples by position, not by arrival order.
*   **Missing positions:** a receiver MUST play format-correct silence (Section 5.3) for any position not received by the time it is needed, and MUST count each such gap.
*   **Late packets:** packets whose positions have already been played MUST be dropped and counted.
*   **Far-ahead packets:** packets more than 200 ms of audio ahead of the play position MUST be dropped and counted; in a stream sent ahead, more than its AHEAD_FRAMES (Section 10.4).
*   **Duplicates:** a duplicate position MAY overwrite the earlier copy.
*   **Missing cycle:** one or more lost packets, detected as a gap in sequence numbers within a stream. A receiver MUST count missing cycles.

## 5. Formats and rates

### 5.1 Format codes

| Code | Name | Bytes per frame (stereo) | Rate field means | Sample layout |
|---|---|---|---|---|
| `0x01` | `S16_LE` | 4 | sample rate, Hz | 16-bit signed, little-endian |
| `0x02` | `S24_3LE` | 6 | sample rate, Hz | 24-bit signed, 3 bytes, little-endian |
| `0x03` | `S24_LE` | 8 | sample rate, Hz | 24-bit signed in the low 3 bytes of a 4-byte little-endian word; top byte is the sign extension |
| `0x04` | `S32_LE` | 8 | sample rate, Hz | 32-bit signed, little-endian |
| `0x10` | `DSD_U32_BE` | 8 | DSD word rate per channel, Hz (DSD rate ÷ 32) | 32 DSD bits per channel per word, oldest bit in the most significant bit, word stored big-endian |
| `0x11` | `DSD_U32_LE` | 8 | DSD word rate per channel, Hz | as `DSD_U32_BE`, word stored little-endian |

Other codes are reserved. A receiver MUST reject an OPEN with an unknown format (ERROR `UNSUPPORTED_FORMAT`).

**DSD word rates:** DSD64 = 88,200, DSD128 = 176,400, DSD256 = 352,800, DSD512 = 705,600, DSD1024 = 1,411,200.

### 5.2 Format rule

*   A sender MUST send a stream only in a `(format, rate)` pair the receiver listed in its latest CAPS.
*   The receiver writes samples to the DAC without converting them. Any conversion is the sender's job.
*   **Bit-perfect padding (informative):** a sender that pads a narrower source into a wider format (for example, 16-bit into `S32_LE`) does so by shifting left and filling with zero bits. That keeps the result bit-perfect.

### 5.3 Silence

*   **PCM formats:** every byte `0x00`.
*   **DSD formats:** every byte `0x69`. Zero bytes are not silence in DSD.

## 6. Control packets

### 6.1 Header

| Offset | Size | Field |
|---|---|---|
| 0 | 2 | magic `0x57 0x46` |
| 2 | 1 | version |
| 3 | 1 | type |
| 4 | 2 | epoch of the side that sent this packet |
| 6 | 2 | payload length in bytes (the TLVs that follow) |
| 8 | … | TLVs |

### 6.2 TLV encoding

*   **Structure:** each TLV is a 1-byte tag, a 1-byte length (0–255) and that many value bytes. TLVs follow one another with no padding.
*   **Malformed packets:** a receiver MUST drop and count the whole packet if any TLV's length runs past the payload length.
*   **Unknown tags:** they MUST be skipped. That rule is what lets later minor revisions add fields.
*   **Repeated tags:** a single-value tag that appears more than once takes its last value. A list tag that appears more than once is joined in order: this is how lists longer than 255 bytes are sent.
*   **Order:** TLVs MAY appear in any order.
*   **Tag ranges:**
    *   `0xF0`–`0xFE` are for experiments and MUST NOT appear in released software.
    *   `0x00` and `0xFF` are reserved.

### 6.3 TLV tags

| Tag | Name | Value | Kind |
|---|---|---|---|
| `0x01` | VERSIONS | one byte per supported version | list |
| `0x02` | NAME | UTF-8: the sender's or receiver's name | single |
| `0x03` | DAC_NAME | UTF-8: the DAC's name | single |
| `0x04` | FORMATS | repeated 5-byte entries: format code (1 byte), rate (4 bytes) | list |
| `0x05` | MAX_PACKET | 2 bytes: largest ETA packet the sender of this TLV can send or receive | single |
| `0x06` | STATE | 1 byte: receiver state. 0 = UNPAIRED, 1 = IDLE, 2 = STREAMING, 3 = NO_DAC | single |
| `0x07` | GENERATION | 2 bytes | single |
| `0x08` | FORMAT | 1 byte format code | single |
| `0x09` | RATE | 4 bytes, meaning per Section 5.1 | single |
| `0x0A` | PACKETS_PER_CYCLE | 1 byte, 1–255 | single |
| `0x0B` | CYCLE_US | 2 bytes: the cycle in µs: 250–4,000, a multiple of 250, or 125 since revision 1.12 (only 500 before revision 1.6) | single |
| `0x0C` | ALSA_BUFFER | 4 bytes: receiver output buffer size in frames | single |
| `0x0D` | ALSA_PERIOD | 4 bytes: receiver output period in frames | single |
| `0x10` | PLAYED_POS | 8 bytes: wire position of the next frame the DAC will play (Section 10) | single |
| `0x11` | OUTPUT_DELAY | 4 bytes: frames written to the DAC driver but not yet played | single |
| `0x12` | RING_LEVEL | 4 bytes: frames received and not yet written to the DAC driver | single |
| `0x13` | COUNTERS | 24 bytes, six 4-byte counters since OPEN: gaps, late packets, packets too far ahead, output underruns, software-timestamp fallbacks, wrong-generation packets | single |
| `0x14` | ARRIVAL_SUMMARY | 8 bytes, four 2-byte values in µs: p50, p99, p99.9 and maximum of packet arrival spacing since OPEN, saturating at 65,535 | single |
| `0x15` | WRITE_SUMMARY | 8 bytes, as ARRIVAL_SUMMARY, for the receiver's output write spacing | single |
| `0x16` | OUTPUT_RUNNING | 1 byte: 1 if the receiver's output to the DAC is running, else 0 | single |
| `0x17` | PROBE_SIZE | 2 bytes: total ETA packet size of the PROBE being sent or acknowledged | single |
| `0x18` | PAD | any bytes; value ignored | list |
| `0x19` | DEVICE_ID | 16 bytes: the sending device's permanent identifier (Section 11.1) | single |
| `0x1A` | BUFFER_MS | 2 bytes: the buffer level the receiver uses, in ms, 10–500 (Sections 8.1, 10.2) | single |
| `0x1B` | OUTPUTS | the receiver's playback devices, repeated entries: flags (1 byte: bit 0 = in use; bit 1 = the leader DAC, revision 1.10, set on it even when it plays alone), id length (1), id (UTF-8), name length (1), name (UTF-8); at most 8 entries, names cut to 40 bytes | list |
| `0x1C` | OUTPUT_ID | UTF-8: a playback device id from OUTPUTS | single; in SET up to 4, in order (revision 1.10) |
| `0x1D` | TAKEOVER | empty: this OPEN may end another paired sender's stream (Section 11) | single |
| `0x1E` | HOST_ID | 16 bytes: the same for every sender on one computer (Section 11.3) | single |
| `0x1F` | PAIR_ID | 16 bytes: in SET, the DEVICE_ID of a waiting sender to pair (Section 11.3) | single |
| `0x20` | ERROR_CODE | 2 bytes (Section 9) | single |
| `0x21` | ERROR_TEXT | UTF-8, for logs only | single |
| `0x22` | WAITING | a sender waiting to pair: DEVICE_ID (16 bytes), name length (1), name (UTF-8, cut to 40 bytes); one TLV per sender, at most 4 (Section 11.3) | single, repeated |
| `0x23` | SYNC_LAG | 8 bytes: the receiver's lag in ns (signed, 4 bytes), then slips since OPEN (4 bytes) (Section 10.3) | single |
| `0x24` | TARGET_LAG | 4 bytes: in SYNC, the lag in ns a follower holds (signed; 1 to 1,000,000,000) (Section 10.3) | single |
| `0x25` | BUFFER_US | revision 1.12. In CAPS 8 bytes: the buffer level, then the smallest the receiver can do; in SET 4 bytes: the level. µs, 250–500,000 | single |
| `0x26` | BLOCK_US | revision 1.13. In CAPS 8 bytes: the USB block in use, then the one asked for (0 = automatic); in SET 4 bytes: the block, 0 = automatic. µs: 125, 250, 500, 1000 or 2000; from revision 1.18 also 5000 and 10000 | single |
| `0x27` | SYSTEM | revision 1.17. UTF-8: the system the receiver runs, a space and its version: `beta-os 1.2.0` | single |
| `0x28` | UPDATE_STEP | 1 byte: 1 = begin, 2 = piece, 3 = end, 4 = keep, 5 = switch (revision 1.20) | single |
| `0x29` | UPDATE_HEADER | 180 bytes: the header of the update file | single |
| `0x2A` | UPDATE_PLACE | 4 bytes: a place in the system file, in bytes from its start | single |
| `0x2B` | UPDATE_DATA | bytes of the system file | list |
| `0x2C` | UPDATE_RESULT | 2 bytes: state, then the reason (0 unless refused) | single |
| `0x2D` | BLOCK_MAX_US | revision 1.18. In CAPS, 4 bytes: the largest USB block the receiver takes, µs. Without it 2000 | single |
| `0x2E` | AHEAD_BYTES | revision 1.19. In CAPS, 8 bytes: about how much music the receiver can store (Section 10.4) | single |
| `0x2F` | AHEAD_FRAMES | revision 1.19. In OPEN, 4 bytes: how many frames ahead of the play position the sender would send; in OPEN_OK: how many it may, the same or fewer (Section 10.4) | single |
| `0x30` | MISSING | revision 1.19. Repeated 12-byte entries: wire position (8 bytes), frames (4 bytes) | list |
| `0x31` | ARRIVED_TO | revision 1.19. In STATUS, 8 bytes: every frame before this position has arrived | single |
| `0x32` | NO_WAY_BACK | revision 1.20. In CAPS, 1 byte: 1 = the other system on the card had its one start and didn't stay (Section 7.5) | single |
| `0x33` | OTHER_SYSTEM | revision 1.20. UTF-8: the name of another system on the card, without a version: `ode-os`. In CAPS: it can be started; in UPDATE: start it (Section 7.5) | single |

## 7. Messages

### 7.1 Types

| Type | Name | From → to | Addressed |
|---|---|---|---|
| `0x01` | AUDIO | sender → receiver | unicast |
| `0x10` | HELLO | sender → any receiver | broadcast |
| `0x11` | CAPS | receiver → sender | unicast |
| `0x12` | OPEN | sender → receiver | unicast |
| `0x13` | OPEN_OK | receiver → sender | unicast |
| `0x14` | CLOSE | sender → receiver | unicast |
| `0x15` | PROBE | sender → receiver | unicast |
| `0x16` | PROBE_OK | receiver → sender | unicast |
| `0x17` | SET | sender → receiver | unicast |
| `0x18` | SYNC | sender → receiver (revision 1.9) | unicast |
| `0x19` | UPDATE | sender → receiver (revision 1.17) | unicast |
| `0x1A` | UPDATE_STATE | receiver → sender (revision 1.17) | unicast |
| `0x20` | STATUS | receiver → sender | unicast |
| `0x21` | NACK | receiver → sender (revision 1.19, Section 10.4) | unicast |
| `0x7F` | ERROR | either | unicast |

### 7.2 Required and optional TLVs

| Message | Required | Optional |
|---|---|---|
| HELLO | VERSIONS | NAME, DEVICE_ID, HOST_ID |
| CAPS | VERSIONS (the one chosen version), NAME, FORMATS, MAX_PACKET, STATE | DAC_NAME, DEVICE_ID, BUFFER_MS, BUFFER_US, OUTPUTS, WAITING, BLOCK_US, BLOCK_MAX_US, AHEAD_BYTES, SYSTEM, NO_WAY_BACK, OTHER_SYSTEM |
| SET | at least one of BUFFER_MS, BUFFER_US, OUTPUT_ID, PAIR_ID, BLOCK_US | — |
| SYNC | GENERATION, TARGET_LAG | — |
| UPDATE | UPDATE_STEP; begin and end: UPDATE_HEADER; piece: UPDATE_PLACE, UPDATE_DATA; keep: SYSTEM; switch: OTHER_SYSTEM | — |
| UPDATE_STATE | UPDATE_RESULT; while receiving: UPDATE_PLACE | — |
| OPEN | GENERATION, FORMAT, RATE, MAX_PACKET, PACKETS_PER_CYCLE, CYCLE_US | TAKEOVER, AHEAD_FRAMES |
| OPEN_OK | GENERATION | ALSA_BUFFER, ALSA_PERIOD, AHEAD_FRAMES |
| CLOSE | GENERATION | — |
| PROBE | PROBE_SIZE, PAD (enough to reach PROBE_SIZE) | — |
| PROBE_OK | PROBE_SIZE | — |
| STATUS | STATE, OUTPUT_RUNNING; and while STREAMING: GENERATION, PLAYED_POS, OUTPUT_DELAY, RING_LEVEL, COUNTERS | ARRIVAL_SUMMARY, WRITE_SUMMARY, SYNC_LAG, ARRIVED_TO |
| NACK | GENERATION, MISSING | — |
| ERROR | ERROR_CODE | VERSIONS, ERROR_TEXT |

*   **Missing required TLV:** the message MUST be dropped and counted. A switch (UPDATE_STEP 5) without OTHER_SYSTEM is refused instead (Section 7.5).
*   **CAPS with an empty FORMATS list** (length 0) means the receiver has no usable DAC (state NO_DAC).

### 7.3 Message rules

*   **HELLO:**
    *   Sent while the sender has no live peer.
    *   VERSIONS lists every version the sender supports.
*   **CAPS:**
    *   Sent in answer to HELLO, and whenever the receiver's formats change (for example, a DAC was plugged in or unplugged).
    *   FORMATS lists every `(format, rate)` pair the DAC accepts without conversion.
    *   MAX_PACKET is the receiver's interface MTU, capped at 8,960.
*   **OPEN:**
    *   Starts a new stream and replaces any current one.
    *   The `(FORMAT, RATE)` pair MUST appear in the receiver's latest CAPS.
    *   MAX_PACKET is the value agreed by PROBE.
    *   PACKETS_PER_CYCLE is computed as in Section 8.2.
*   **OPEN_OK:**
    *   Sent once the receiver is ready to accept audio for that generation.
    *   Repeated OPENs for the receiver's current generation MUST be answered with OPEN_OK again and change nothing else.
*   **CLOSE:**
    *   The receiver stops accepting audio for that generation, plays out what it has already queued to the DAC (at most about 20 ms), then goes IDLE.
    *   A CLOSE for a generation that isn't current changes nothing.
    *   The sender learns the CLOSE took effect from the next STATUS showing IDLE.
*   **PROBE / PROBE_OK:** see Section 8.3.
*   **STATUS:** sent by a paired receiver to each of its paired peers every 100 ms ± 10 ms, in every state, whether or not a stream is open. A sender that isn't streaming ignores the stream fields (GENERATION does not match its own).
*   **ERROR:** see Section 9. An implementation MUST NOT send more than one ERROR per second to the same peer.

### 7.4 Remote settings (SET)

*   **Who:** only a paired sender (Section 11). A receiver MUST ignore SET from anyone else, and MAY ignore all SET by local configuration.
*   **BUFFER_MS:** the receiver changes its buffer level (10–500 ms) exactly as a local change would (Section 10.2): it ends a running stream and sends CAPS to its paired senders.
*   **BUFFER_US (revision 1.12):** the same in µs, for a level under 10 ms; it goes before a BUFFER_MS beside it. A sender MUST NOT send it below the smallest level in the receiver's CAPS, nor below two of its send cycles. A receiver answers a level it can't do with ERROR `BAD_SETTING`.
*   **PAIR_ID:** the receiver pairs the waiting sender with that DEVICE_ID (Section 11.3).
*   **OUTPUT_ID:** the receiver switches to that playback device (an id from its latest OUTPUTS): it stops a running stream, opens the device, and sends CAPS with the new formats.
*   **Several OUTPUT_IDs (revision 1.10):** a receiver that plays several DACs (Section 10.1) takes up to 4, in order: the first leads. More than it supports, an unknown id or one listed twice gets ERROR `BAD_SETTING`. A receiver before 1.10 keeps only the last and plays that device alone (Appendix A.17).
*   **BLOCK_US (revision 1.13):** the receiver hands sound to its USB controller in blocks of this size, or chooses it from its buffer level again (0). It ends a running stream, as for BUFFER_MS. A block of more than half the buffer level, or one the DAC can't take, gets ERROR `BAD_SETTING`; a later buffer level under two blocks makes it automatic again. It isn't kept over a restart. A sender MUST NOT send it to a receiver whose CAPS has no BLOCK_US. It MUST NOT ask for more than BLOCK_MAX_US, or 2000 without that.
*   **Reply:** the new CAPS. A value it can't use gets ERROR `BAD_SETTING` and changes nothing.
*   **Rate:** a sender SHOULD NOT send more than one SET per second.

### 7.5 Updating a receiver (revision 1.17)

Optional. A receiver that can be updated says which system it runs in CAPS (SYSTEM). A sender MUST NOT send UPDATE to a receiver without it; it tells the user to write the card by hand. The file, its header and the form of names and versions: [`update.md`](update.md).

UPDATE_RESULT is a state and a reason:

| State | | Reason (`ETA_UPD_E…`) | |
|---|---|---|---|
| 1 | receiving; UPDATE_PLACE is the next place wanted | 1 HEADER, 2 KEY, 3 SIGNATURE | not ours, or damaged |
| 2 | writing and checking the card | 4 SYSTEM, 5 BOARD, 6 OLDER, 7 SIZE | not for this receiver |
| 3 | written; the receiver restarts to try it | 8 DATA, 12 WRITE | the data or the card is bad |
| 4 | kept | 9 TRIAL, 10 BUSY | not now |
| 5 | refused, and why | 11 NOTBEGUN | nothing begun, or given up; nothing to keep |

*   **Who:** a paired sender. UPDATE from anyone else MUST be ignored, without an answer.
*   **One question, one answer:** every UPDATE gets one UPDATE_STATE, sent only to its sender. The sender waits for it before the next step, and repeats the step after 200 ms without one. After 10 s without any answer it tells the user.
*   **Begin:** the receiver checks in this order, the cheap things first: itself on trial; a stream open, or another peer updating; the form of the header; the signature; system, board, version and size. It MUST NOT check more than one signature per second (BUSY). When it refuses a header for KEY, SIGNATURE, SYSTEM, BOARD, OLDER or SIZE, it keeps the header and gives the same answer to the same header without checking again. BUSY and TRIAL are for now only: they are not kept, and the sender may try again after 1 s. Nothing is stored before all of it passes.
*   **Piece:** 1 to 1,275 bytes in UPDATE_DATA fields of up to 255, joined in order (`eta_tlv_join`), at most 1,302 bytes in all; less when MAX_PACKET is smaller. Only a piece at exactly the place wanted, that ends within the length in the header, is stored. Any other (repeated, early, overlapping, too long) is dropped whole. Both get the next place wanted, so the sender always goes on from the answer.
*   **End:** only when the place wanted is the length, else the answer is "receiving". Then "writing" until the card is written and read back, and "written" or "refused". Repeating "end" asks again and starts nothing twice. After "written" the receiver goes on answering for 1 s, then restarts. When that answer is lost, the new version in CAPS says the same.
*   **Carrying on:** "begin" with the same 180 bytes, from the same or another paired peer, gives the place wanted, not 0, as long as the receiver has the pieces: after a pause, a give-up or a restart of its program. Another header starts from 0. A stream opened after a give-up MAY free them.
*   **One computer at a time:** from "begin" to "written", refused or given up, the update belongs to that peer, by DEVICE_ID, so also after it restarts or moves. Others get BUSY.
*   **Giving up:** 10 s without a new piece while "receiving". A repeated or misplaced piece doesn't count; "begin" with the same header does. This clock doesn't run while "writing". A whole update may take 10 minutes from its first "begin"; carrying on with the same header doesn't start that again. After it the update is given up, its pieces are freed and music is allowed. "Writing" may take 15 minutes. After that the receiver ends it, answers "refused" with WRITE, and allows music. It refuses "begin" with BUSY until nothing writes any more.
*   **No music meanwhile:** OPEN gets ERROR `BUSY` (`0x0007`), also with TAKEOVER, which senders of any revision already handle. STATUS, HELLO and PROBE go on as always.
*   **Keep:** SYSTEM names the version to keep. If it is the running one, the receiver makes it the usual one, if it isn't yet, and answers "kept", every time it is asked. Otherwise it refuses with NOTBEGUN and changes nothing.
*   **The sender** MUST NOT switch to another receiver (Section 11.5) between "begin" and "kept". It sends "keep" once CAPS has the new SYSTEM and, if there was a DAC before, a DAC again.

**Another system on the card (revision 1.20).** A card may hold a second system beside the one that runs, such as ODE beside βETA OS. CAPS says so with two tags, only beside SYSTEM. Every CAPS counts anew: a tag that is missing takes back what an earlier CAPS said.

*   **OTHER_SYSTEM in CAPS:** the system with this name is whole on the card and can be started. The receiver leaves it out when there is none, when only a part of one was written, and while one still waits for its first start. The name has the form of the system in an update file ([`update.md`](update.md)), 1 to 15 characters. A sender takes any other value as no tag.
*   **NO_WAY_BACK in CAPS:** 1 = the other system had its one start and didn't stay. The receiver leaves it out when that isn't so, or when it doesn't know. A sender takes only one byte with the value 1 as yes. It is only a warning for the user, before a file with another system is sent and before a switch. The receiver refuses nothing for it, and OTHER_SYSTEM may stand beside it.
*   **Switch** (UPDATE_STEP 5): OTHER_SYSTEM names the system to start. A sender MUST NOT send it to a receiver whose latest CAPS doesn't have that name in OTHER_SYSTEM: an earlier receiver doesn't answer it. The sender SHOULD ask the user first, and closes its own stream before it asks.
*   **The answer** is UPDATE_STATE: 2 = getting ready, ask again after 0.5 s; 3 = the receiver restarts into the other system, 3 s after it got ready; 5 = refused, and why. Asking again gets the current state and starts nothing twice. From 2 on, until the restart or a refusal, OPEN gets ERROR `BUSY` and "begin" is refused with BUSY.
*   **Refused,** checked in this order: the name; on trial, or waiting for its first start; on the card and whole; busy; ready to start.

| Reason | When |
|---|---|
| 4 SYSTEM | that system isn't on the card or isn't whole, or UPDATE has no OTHER_SYSTEM |
| 9 TRIAL | the receiver is itself on trial, or the other system still waits for its first start |
| 10 BUSY | a stream is open, or an update is coming in or being written. The sender may ask again every second, and SHOULD give up after 15 s |
| 12 WRITE | the receiver couldn't get the other system ready |

*   **One start:** the receiver gives the other system one start. That system makes itself the usual one once it is up. If it doesn't, the next start is the first system's again.
*   **After "written",** or after 10 s of silence that follow a "writing", the sender waits up to 5 minutes for the restart. Meanwhile it MUST NOT move to any receiver (Section 11.5) but the one meant. The other system is another receiver: it has its own DEVICE_ID and NAME. The switch worked when a receiver answers whose SYSTEM has the name asked for, and that didn't answer before the switch; the sender then pairs with that one. To know who answered before, it SHOULD say HELLO to everyone before it asks for the switch. It failed when the old receiver answers again with a new epoch and its old system in SYSTEM. When neither answers, the sender can't tell: the other system may be up without ETA, or without a SYSTEM.

## 8. Streams

### 8.1 Opening a stream

1.  If `max_packet` isn't yet known for this link, the sender runs PROBE (Section 8.3).
2.  The sender picks a new generation and sends OPEN.
    *   The first generation after the sender process starts MUST be random.
    *   Each later one is the previous value + 1, wrapping from 65,535 to 0.
3.  The receiver checks the request, prepares its output and answers OPEN_OK. If it can't, it answers ERROR (`UNSUPPORTED_FORMAT`, `BAD_PACKET_SIZE` or `NO_DAC`).
4.  After OPEN_OK, the sender starts the cycle at wire position 0, sequence 0.

**Starting playback.** A receiver MUST NOT start playback until it has buffered at least 10 ms of audio, or its BUFFER_US level when that is lower (revision 1.12). It SHOULD start once it holds its buffer level (the BUFFER_MS it sent in CAPS, else 50 ms), counting frames queued to the DAC driver plus frames received and not yet written.

**Changing format.** A sender MUST send a new OPEN, with a new generation, for any change of format or rate.

**Switching between PCM and DSD.** The sender SHOULD send at least 50 ms of silence at the start of the new stream. The receiver MAY add its own.

### 8.2 Packets per cycle

The sender computes:

```text
sample_payload    = max_packet − 24
max_due           = ceil(rate × cycle × 1.0005) + 1      (cycle in seconds: CYCLE_US ÷ 1,000,000)
packets_per_cycle = ceil(max_due × bytes_per_frame ÷ sample_payload)
```

*   **`max_due`:** the largest number of frames one cycle may need. The 1.0005 allows for the sender's rate being up to 500 ppm fast; the +1 allows for wake-up timing.
*   **Rate for DSD formats:** the word rate.
*   **Fixed per stream:** the value doesn't change during a stream, and neither does the cycle.
*   **Choosing the cycle (informative):** a shorter cycle sends more, smaller packets (steadier on a quiet wired link, more interrupts); a longer one sends fewer, larger packets (less load, better for Wi-Fi). The buffer level is independent of it.
*   **Receivers:** a receiver MUST accept any CYCLE_US in range and judge arrival spacing against it. Before revision 1.6, receivers accept only 500.

### 8.3 PROBE: agreeing the packet size

1.  The sender proposes a size *S* = the smaller of its own MTU and CAPS MAX_PACKET, capped at 8,960.
2.  It sends a PROBE whose total ETA packet size is exactly *S*, with PROBE_SIZE = *S* and a PAD TLV (repeated if needed) filling the rest.
3.  A receiver that gets a PROBE with the right magic, from its paired peer or (if unpaired) the sender it just answered, MUST answer PROBE_OK with the same PROBE_SIZE.
4.  If PROBE_OK doesn't arrive within 200 ms, the sender retries. After 3 tries in total it sets `max_packet` to the smaller of *S* and 1,500 (1,452 on the UDP binding, Section 2.5) and goes on without probing again.
5.  The agreed `max_packet` stays valid until either side's epoch changes or the link goes down.

## 9. Errors and versions

### 9.1 Error codes

| Code | Name | Sent by | When | Required response |
|---|---|---|---|---|
| `0x0001` | UNSUPPORTED_VERSION | either | No version in common | Include VERSIONS. The other side MUST stop sending to that peer and report the mismatch to the user. |
| `0x0002` | UNSUPPORTED_FORMAT | receiver | OPEN for a pair not in CAPS | The sender MUST NOT retry the same pair. It re-reads CAPS (sending HELLO if needed) and chooses again, or reports to the user. |
| `0x0003` | NOT_PAIRED | receiver | HELLO, PROBE or OPEN from an address that is not one of its paired peers | The sender MUST stop sending to that receiver and tell the user it is paired to another Mac. |
| `0x0004` | NO_DAC | receiver | OPEN while in NO_DAC | The sender goes to READY and waits for a CAPS with formats. |
| `0x0005` | BAD_PACKET_SIZE | receiver | OPEN MAX_PACKET above the receiver's limit, PACKETS_PER_CYCLE inconsistent with Section 8.2, or CYCLE_US out of range | The sender re-runs PROBE, then sends OPEN again; a sender using a cycle other than 500 µs first falls back to 500 for that receiver (it may predate revision 1.6). |
| `0x0006` | INTERNAL | either | Any other failure | The other side logs ERROR_TEXT. A sender goes to FAULT. |
| `0x0007` | BUSY | receiver | OPEN from a paired sender while another paired sender's stream is open | The sender goes to READY and SHOULD send OPEN again no sooner than 1 s later; it MAY tell the user it is waiting. A sender acts on BUSY only while waiting for OPEN_OK. |

| `0x0008` | BAD_SETTING | receiver | SET with a buffer level out of range or an unknown device id | The sender reports it to the user; nothing changed. |
| `0x0009` | TAKEN_OVER | receiver | Another paired sender's OPEN with TAKEOVER ended this sender's stream | The sender stops sending audio and goes to READY. It MUST NOT send OPEN with TAKEOVER again until its own audio starts anew (Section 11); it MAY send OPEN without it, which gets BUSY while the other stream is open. |

Codes `0x000A`–`0x7FFF` are reserved. Codes `0x8000`–`0xFFFF` are for experiments.

### 9.2 Choosing a version

1.  HELLO lists the sender's versions in VERSIONS.
2.  The receiver picks the highest version both support, sends CAPS with that number in its header, and gives it as the only value in VERSIONS.
3.  From then on, both sides use that version until either epoch changes.
4.  If there is no common version, the receiver sends ERROR `UNSUPPORTED_VERSION`, with its own versions in VERSIONS, using the highest version both sides can parse. Version 1 implementations parse only version 1.

## 10. Clock behavior

These are the minimum rules that let any sender follow any receiver's DAC clock. The control algorithm itself is not part of the protocol (see the design document).

### 10.1 Receiver

*   **PLAYED_POS:** STATUS MUST carry the wire position of the next frame the DAC will play. Compute it as the position just past the last frame written to the DAC driver, minus OUTPUT_DELAY.
*   **Silence counts as audio:** frames of silence written for missing positions MUST advance positions exactly as real audio would, so PLAYED_POS stays in the sender's coordinates through gaps and underruns.
*   **OUTPUT_RUNNING:** MUST be 1 only while the DAC is actually consuming frames.
*   **Several DACs (revision 1.10):** a receiver MAY play one stream to several playback devices. The first chosen is the **leader DAC**: PLAYED_POS, OUTPUT_DELAY, OUTPUT_RUNNING and SYNC_LAG describe it alone, so the sender (and a group, Section 10.3) follows its clock. The others are **follower DACs**, held to it by the receiver without any message:
    *   all open in the stream's format and rate. One that can't take it sits the stream out and the leader plays alone; CAPS lists the leader's formats.
    *   the receiver frees a received frame only once every running DAC has taken it.
    *   at least once per cycle it compares each follower's play position with the leader's at the same instant, less the difference in their latencies past the driver (frames, at the nominal rate). It smooths the error and slips as a group follower does (Section 10.3: ¾ frame, one slip per cycle, two frames on DoP), and restarts that DAC alone, aligned, past 2 ms or after its own underrun. The leader and the other DACs play on.
    *   a leader underrun or restart restarts the followers with it.

### 10.2 Sender

*   **Buffer level:** the sender keeps a level of audio buffered at the receiver, defined as:

    ```text
    level = position just past the last frame sent − PLAYED_POS
    ```

    It holds this near a target by changing the rate at which it produces frames. The level is signed and can briefly go negative.
*   **No resampling:** the sender MUST follow the DAC by changing its frame rate, never by resampling.
*   **Limits:** it MUST NOT change its rate offset by more than 20 ppm per second, and MUST NOT let the offset exceed ±500 ppm of nominal.
*   **Lost STATUS:** if no STATUS arrives for 500 ms, the sender MUST hold its rate offset where it is.
*   **Target level:** the sender aims for the receiver's BUFFER_MS from its latest CAPS, or 50 ms if CAPS had none; a sender that knows BUFFER_US takes the level from it instead. A larger level rides out longer network stalls (Wi-Fi); a smaller one lowers latency. A sender that reports output latency to its audio system SHOULD include the level.
*   **Changing the level:** a receiver that changes its BUFFER_MS sends CAPS to its paired senders and ends a running stream as if T_IDLE had expired, so the next stream starts at the new level.

### 10.3 Group sync (revision 1.9)

A group's receivers each follow their own DAC, and a sender's rate can follow only one of them (the leader, Section 11.4). The others stay in step with the leader by measuring the same quantity and holding it equal.

*   **Lag:** for each cycle-start AUDIO packet of its stream, a receiver of revision 1.9 takes the packet's wire position minus the position its DAC plays at the packet's arrival time (PLAYED_POS, interpolated between output writes), in frames; converts it to ns at the nominal rate; and adds the DAC's own latency past its driver, a per-device setting (0 if unknown). It smooths the samples over no more than 0.5 s, tracking drift, and reports the result in every STATUS while it has one (SYNC_LAG), with the number of slips since OPEN. Arrival time is the packet's receive timestamp where the receiver has one.
*   **Why it syncs:** the sender sends each member's cycle-start packet of a cycle together (Section 11.4), all carrying the same audio. Two receivers whose lags are equal play that audio at the same instant, to within the difference in the packets' network delay.
*   **SYNC:** about every 100 ms, the sender sends each follower SYNC with the leader's latest SYNC_LAG as TARGET_LAG, if it has one from the last 500 ms. It sends none to the leader.
*   **Follower:** a receiver that gets SYNC for its current stream, from the sender of that stream, holds its lag at TARGET_LAG:
    *   output that starts while it follows starts once TARGET_LAG (less its DAC latency) of audio is ahead of the play position. What it queues to the DAC is part of that audio, not extra.
    *   when its lag is more than ¾ of a frame above the target, it drops one frame from the audio it writes; when more than ¾ of a frame below, it plays one frame twice. At most one slip per cycle, none until it has 0.5 s of samples. This is the only time a receiver plays a frame other than once, and only followers do it; a slip MUST touch one frame and MUST NOT resample.
    *   **DoP:** while the stream carries DoP (the top byte of each sample alternating `0x05` and `0xFA`), a slip MUST drop or repeat two consecutive frames instead, so the markers keep alternating, and the thresholds become 1¾ frames.
    *   when the error exceeds 2 ms (a start, or a step in the network), it stops output and starts again as Section 8.1 says, but at the level that gives TARGET_LAG instead of BUFFER_MS, dropping any extra audio.
    *   with no valid SYNC for 2 s, or a new stream, it stops following and plays as a leader.
*   **Leader:** never slips. Its sender follows its DAC as Section 10.2 says.
*   **SYNC for another generation**, from another sender, or with TARGET_LAG out of range: drop it.

### 10.4 Songs sent ahead (revision 1.19)

A sender that plays files knows the sound long before it is due. Sent ahead and stored in the receiver, it plays on while the network is gone. Only for one receiver; live sound can't be sent this way.

*   **Asking:** a receiver that can store music says about how much in CAPS (AHEAD_BYTES). A sender MAY then add AHEAD_FRAMES to OPEN. The receiver measures what it has at that moment and answers with AHEAD_FRAMES in OPEN_OK: what it grants, never more than asked. Without it in OPEN_OK the stream is an ordinary one. A repeated OPEN gets the same answer.
*   **What doesn't apply to such a stream:** Section 4.2's rules on cycles (PACKETS_PER_CYCLE and CYCLE_US are sent and checked as always, but no packet carries the cycle-start flag, positions may repeat, and any number of packets may be sent at once), Sections 10.2 and 10.3, and SYNC. `seq` counts every packet sent, a repeated one too.
*   **How far:** the sender MUST NOT send past PLAYED_POS + the granted AHEAD_FRAMES. The receiver MAY drop less than that when its memory runs short; it isn't lost, since ARRIVED_TO doesn't pass it.
*   **How fast:** the sender SHOULD pace what it sends (informative: four times playing speed, up to 50 Mbit/s but at least 1.5 times playing speed), and SHOULD send nothing new after 300 ms without STATUS.
*   **What has arrived:** STATUS carries ARRIVED_TO. While frames before the newest received one are missing, the receiver sends a NACK with each STATUS, listing up to 100 missing ranges, the first to be played first. Each NACK replaces the one before.
*   **Sending again:** missing ranges go before new sound, under the same positions, and SHOULD NOT be repeated within 200 ms. When ARRIVED_TO stands still for 300 ms below what was sent and nothing is listed, the sender sends again from ARRIVED_TO. It MUST keep what it has sent from ARRIVED_TO on, and so limits how far past it it sends.
*   **Start:** output starts once 0.5 s without holes is stored, or, with less, once nothing has arrived for 0.5 s.
*   **A hole at the play position:** up to 100 ms of it is played as silence and counted as a gap, like today. When more is missing, or nothing is stored, the receiver plays silence and PLAYED_POS stands still. This is the exception to Section 10.1's rule that silence counts as audio. Playing goes on from that position once 0.5 s is stored, or the hole is filled and nothing has arrived for 0.5 s.
*   **No skipping:** late packets and output underruns never make the receiver leave out stored sound or end the stream.
*   **How long it lives:** T_IDLE counts from the moment nothing is left to play. The sender keeps the stream without STATUS until 2 s after RING_LEVEL and OUTPUT_DELAY of the last one must have been played; in that time T_STATUS does not expire, and it says HELLO once a second to the same receiver. The receiver's own link going down doesn't end the stream or its pairing.
*   **The end:** when such a stream ends for any reason but a lost DAC (CLOSE, a new OPEN, a takeover), the receiver drops what is stored. It first fades PCM out over 5 ms, or plays 5 ms of DSD silence for DSD and DoP, and answers a new OPEN only after that. Until the next OPEN, STATUS in state IDLE carries GENERATION and the final PLAYED_POS, so that the sender knows where to go on. During the fade they may be missing: the sender then waits for a later STATUS, 2 s at most.
*   **Nobody in control:** a receiver ends the stream when a control packet of its sender carries a new epoch. A sender that wants no stream and sees STATUS with state STREAMING and a generation of its own sends CLOSE for it. STATUS with another generation, later than 300 ms after OPEN_OK, means the same as TAKEN_OVER.

## 11. Pairing

*   **Unpaired receiver:**
    *   Answers the first HELLO it receives with a supported version by sending CAPS.
    *   It then **pairs** with that HELLO's source address (MAC, or link-local IPv6 address on the UDP binding) and stores it so the pairing survives a restart.
*   **Paired receiver:**
    *   Has 1 to 8 paired peers. It answers HELLO, PROBE and OPEN only from them; other senders get ERROR `NOT_PAIRED`.
    *   Further senders are paired by a local user action, or as Section 11.3 says, up to 8.
    *   **One stream at a time.** While a paired peer's stream is open, an OPEN from another paired peer gets ERROR `BUSY`, unless that OPEN is valid and carries TAKEOVER (revision 1.7): then the receiver sends ERROR `TAKEN_OVER` to the streaming peer, ends its stream as if it had sent CLOSE, and handles the OPEN. An OPEN with TAKEOVER that isn't valid gets its ERROR (Section 9.1) and ends nothing. Otherwise the first sender to open keeps the DAC until it sends CLOSE or the stream times out (T_IDLE, Section 12.3).
    *   **When a sender uses TAKEOVER.** Only on the first OPEN after its audio starts anew: the source device starting, or sound after at least 2 s of digital silence. Never on a retry after TAKEN_OVER or BUSY, so two senders can't take the receiver back and forth. While the receiver is STREAMING from another sender, a sender SHOULD wait for 1.5 s of sound first, so a short sound (a notification) doesn't cut off the other's music; an IDLE receiver it opens at once. Newest audio wins.
    *   **Silence.** A sender SHOULD close its stream after 5 s of nothing but digital silence (all samples zero), so an idle computer doesn't hold the receiver, and open again (with TAKEOVER) when sound returns.
    *   STATUS goes to every paired peer, so waiting senders see the receiver return to IDLE.
*   **Sender:**
    *   Pairs with the source address of the first CAPS it accepts, and stores it.
    *   It then accepts STATUS, CAPS, OPEN_OK, PROBE_OK and ERROR only from that address.
*   **Clearing a pairing:** a local user action on each side, for one peer or all of them. There is no wire message for it.

### 11.1 Device identity and moving peers

*   **DEVICE_ID:** 16 random bytes a device generates once, stores, and sends in every HELLO and CAPS. It never changes (a factory reset may make a new one). Revision 1.3 implementations MUST send it. With key-based pairing (planned), it becomes derived from the device's public key.
*   **What pairing stores:** the peer's DEVICE_ID if it sent one, else its address (as in revision 1.2). It also stores the peer's last address and binding, to send to.
*   **Recognising a peer:** a HELLO (at a receiver) or CAPS (at a sender) whose DEVICE_ID matches a paired peer comes from that peer, whatever its source address, interface or binding.
*   **Moving:** when that address or binding differs from the stored one, the device updates the stored address, answers there, and from then on accepts the peer's other messages only at the new address (Section 2.5). A receiver streaming to that peer ends the old stream as if T_IDLE had expired; the sender opens a new one on the new path with a new generation. Moving is how a sender that changed interface (by user choice or failover) keeps its pairing.
*   **Heard at two addresses while playing:** a sender on a cable and Wi-Fi at once says HELLO on both (Section 11.8). While a receiver is STREAMING from a peer and AUDIO came from its stored address in the last 500 ms, a HELLO with that peer's DEVICE_ID from another address or binding MUST be answered with CAPS, but MUST NOT change the stored address or end the stream. The receiver also answers PROBE there. It MUST NOT answer OPEN there with NOT_PAIRED; it leaves it unanswered, and the sender repeats it (T_OPEN). When no AUDIO has come from the stored address for 500 ms, and none since the peer last asked at the other one, the peer has moved.
*   **A receiver set up again (revision 1.11):** a CAPS from the paired receiver's address and binding with another DEVICE_ID. If its NAME is the paired receiver's, a sender SHOULD store the new DEVICE_ID and go on: the receiver was reinstalled or lost its state. Otherwise it is another device: the sender MUST NOT take it for the paired one; Section 11.5 says when it switches to it.
*   **Messages without DEVICE_ID** (from revision 1.2 peers) are matched by address only and never move a peer.

### 11.2 Paths and failover (optional)

*   **Path:** one way to reach the paired receiver: an interface plus a binding (raw Ethernet, or UDP to a discovered address). A sender learns paths from HELLO answers and from DNS-SD (Section 2.6).
*   **Path order:** wired raw Ethernet, then wired UDP, then Wi-Fi raw Ethernet, then Wi-Fi UDP (Wi-Fi is experimental in version 1). A user MAY pin one path.
*   **Automatic choice:** a sender that picks the path itself SHOULD try wired paths first and add Wi-Fi paths only when no wired path has a link or none answered within 3 HELLO intervals.
*   **Failover:** when T_STATUS expires on the current path, a sender with failover enabled tries the next path in order: it sends HELLO unicast there and, on a CAPS with the paired DEVICE_ID, resumes (READY, then a new OPEN). A sender with failover disabled stays on its path and keeps sending HELLO there (Section 12.1, FAULT). Failover MUST be off unless the user turns it on: a path change interrupts the audio for at least one stream start, and a Wi-Fi path may not be bit-perfect in practice.
*   **Returning:** a sender on a Wi-Fi path SHOULD keep looking for its receiver on wired paths while no audio is playing (HELLO every 2 s) and move back to the first one that answers with the paired DEVICE_ID.

### 11.3 Pairing more senders (revision 1.8)

*   **Same computer:** a sender MAY send HOST_ID in HELLO: 16 bytes derived from the computer's own identifier, the same for every sender on it, and not that identifier itself. A paired receiver stores each peer's HOST_ID with its pairing. A HELLO with a DEVICE_ID no peer has and the HOST_ID of a paired peer is paired at once, as if the user had paired it.
*   **Waiting senders:** a paired receiver lists, in CAPS to its peers, senders that said HELLO in the last 60 s with a DEVICE_ID and aren't paired (WAITING, at most 4). It sends CAPS to every peer when a sender starts waiting (new, or not heard for 60 s) and when one is paired.
*   **Letting one in:** a paired sender pairs a waiting sender with SET PAIR_ID. The receiver answers with CAPS to every peer, the new one included; an unknown DEVICE_ID or a full list gets ERROR `BAD_SETTING`. A receiver that ignores SET by local configuration (Section 7.4) ignores PAIR_ID too.
*   **Pairing everyone (revision 1.12):** a receiver MAY pair every sender that says HELLO while it has room, by local configuration. A sender the user unpairs there one by one SHOULD stay out until someone lets it in, also when it was the last one paired. Any computer on the network can then take over the DAC (Section 7.4 and TAKEOVER included), so a receiver SHOULD offer a way to turn it off.
*   **Trust:** the first and third rules extend trust from a peer the user already paired; pairing everyone trusts the whole network. None adds authentication: HOST_ID can be copied like DEVICE_ID (Section 14).

### 11.4 Groups (revision 1.9)

*   **Members:** a sender MAY play to a group of up to 8 receivers, chosen by the user in order. Each member is paired (Section 11), probed and opened on its own, with its own generation, `max_packet` and packets per cycle; one failing or leaving doesn't stop the others.
*   **One stream of audio:** the members get the same frames in one format and rate, which every member lists in CAPS. Each member's wire positions start at 0 at its own OPEN_OK: a sender keeps one group position and sends member *i* `group position − base_i`, where `base_i` is the group position at that member's OPEN_OK.
*   **Starting:** the sender starts its cycle once every member it opened has answered OPEN_OK, or 300 ms after the first did. A member that opens later joins the running cycle at the current group position.
*   **Each cycle:** the sender sends every member the same frames, splitting them into each member's packets, and interleaves the members' packets (the first of each, then the second of each, …), turning the order every cycle, so no member's cycle-start packet always goes last.
*   **Leader:** the first member in the user's order that is streaming. The sender's clock follows it alone (Section 10.2) and aims for the largest BUFFER_MS of the members. When it leaves, the next takes over.
*   **Receivers before 1.9** play the stream unsynced (they drop SYNC). A sender SHOULD show which members report SYNC_LAG and, for the followers, their lag minus the leader's.

### 11.5 A new receiver in place of one that is gone (revision 1.14)

A sender with one receiver, in DISCOVERING or FAULT (so never during a stream), or since revision 1.15 with a group none of whose members answers, SHOULD pair with another one by itself, as follows. Only a CAPS with a DEVICE_ID counts as an answer.

*   **At the same address:** another DEVICE_ID answers at the paired receiver's address (a new card in the same computer). The sender switches at once, on any interface: the old one can't answer beside it. Not for a group.
*   **Turned on since:** a receiver that first answered 3 s or more after the paired one went silent (7 s on Wi-Fi, which is asked later) was turned on after it, so the user means that one. The sender switches once it has answered for 3 s with the paired one still silent: a sender whose own cable comes back hears both. Of several, the one that began to answer last.
*   **On all along:** otherwise the paired one may only be restarting. The sender switches after 60 s of silence.
*   **Which one,** when that doesn't settle it (several were on all along, or began to answer the same HELLO): the one this sender played to last. If it played to none of them, the user chooses.
*   **Asking:** a sender in FAULT, which says HELLO to its receiver alone, asks everyone from the second round, and on Wi-Fi from about the fifth. It SHOULD remember at least the last 16 receivers it played to.
*   **Never:** when nobody answers (more likely the sender's own cable); while a member of the group answers; to a receiver on Wi-Fi only that this sender never played to; to one that is streaming from another sender; to one that answers NOT_PAIRED, so pairing everyone turned off at a receiver (Section 11.3) also keeps senders from switching to it.
*   **What the computer plays doesn't matter:** an application that goes on playing while its receiver is gone doesn't hold the switch back, and its sound goes on at the new receiver. The sender applies the volume before sending, so it stays the same number; how loud that is depends on the new amplifier.
*   **Not new audio:** the first OPEN after a switch leaves out TAKEOVER (Section 11). When another sender, also one on the same computer, got to the new receiver first, this one waits until it stops, or until the user starts new music here.
*   **Off:** a sender SHOULD let the user turn all of this off. It then waits for its own receiver, and says so when another one answers at that address. A receiver with the same name that was set up again is still followed (Section 11.1).
*   **Afterwards:** the new receiver is the paired one, also after a restart and when the old one returns. The sender SHOULD tell the user which receiver it left and which it plays to now.
*   **Known limits:** a receiver switched off for a minute loses its sender to another one that is on, even in another room. After a power cut the receiver that starts first gets the sender. A receiver that restarts while another is turned on loses it too. Choosing the receiver again brings the sender back.

### 11.6 A receiver that doesn't answer is switched off (revision 1.15)

"Not answering" is DISCOVERING or FAULT.

*   **In a group:** a member that hasn't answered for 60 s, while another member did, leaves the group, also for the next start. The others play on: their streams aren't stopped or opened again for it. A member back before that joins the running stream (Section 11.4). When no member answers, all stay (more likely the sender's own cable), unless Section 11.5 applies.
*   **Choosing another receiver** while a chosen one hasn't answered for 3 s puts the new one in its place, instead of making a group with it.
*   **Shown:** the sender SHOULD list the receiver as off and "not answering" for 10 minutes, or until it answers a HELLO (sent to everyone every 5 s meanwhile). It is then available again, and stays off until the user chooses it.
*   A sender told on its command line which receivers to play to keeps them.

### 11.7 The default settings when a first stream fails (revision 1.15)

The first stream after pairing with a receiver, or after switching to it, fails when OPEN gets no answer or an error that points at the settings, or when the receiver's output doesn't run 5 s after OPEN_OK.

*   The sender then SHOULD try once more with a 20 ms buffer (SET, Section 7.4; the receiver's smallest if that is larger) and a 500 µs cycle. If that plays for 5 s it keeps and saves them, and tells the user. If not, it puts back both of the user's settings, tells the user, and doesn't try again for this pairing.
*   **Never:** for BUSY, NOT_PAIRED, or a receiver without a DAC, which it tells the user instead; in a group; for a receiver whose first stream played; after the user picks a buffer or cycle themself.

### 11.8 A receiver that is turned on joins the music (revision 1.16)

While it plays, a sender SHOULD let other receivers join by themselves. It sends a HELLO to everyone every 5 s for this. The running streams go on: the newcomer gets its own OPEN and enters at the present position (Section 11.4). A receiver that already plays for this sender gets that HELLO on every path they share; it answers and plays on (Section 11.1).

*   **Who joins:** a receiver that answers with a DEVICE_ID, on a cable, or on Wi-Fi when this sender played to it before; at most eight in all. How long it has been on doesn't matter.
*   **Who doesn't:** one that plays for another sender, or did within the last 60 s; one that answers NOT_PAIRED; one that lacks the format and rate now playing (the sender SHOULD say so, and never lowers the quality for it); any, when the leader reports no SYNC_LAG, since nobody can follow it (Section 10.3).
*   **Never a takeover:** OPEN to a receiver that joins by itself leaves out TAKEOVER. On BUSY or TAKEN_OVER the sender lets it go.
*   **Taken out by the user:** it stays out, also after a restart of either side, until the user chooses it again.
*   **A newcomer that doesn't start,** or isn't within 1 ms of the leader for 5 s, or reports no SYNC_LAG, is switched off and shown as "couldn't stay in sync". The others play on.
*   **A member that was in sync** and is off by more than 1 ms for 5 s gets a new stream. When one member loses its stream or its sync three times within 60 s, the group has failed: the newest member that plays goes on alone, the others are switched off, and the sender doesn't rebuild the group by itself.
*   **Buffer:** the level is the largest any member asks for (Section 11.4), and at least 200 ms with a member on Wi-Fi. When it has to grow by more than 50 ms during a stream, the sender moves the positions of the next AUDIO ahead by the difference: every receiver plays that much silence once. It first sends the followers the leader's coming lag in SYNC, and keeps to it for 5 s or until the leader runs dry, as the leader's reported lag follows slowly. The level doesn't shrink before the stream ends. Not during DoP, which the silence would break.
*   **Afterwards:** a receiver that joined by itself isn't one the user chose: it doesn't limit the formats offered, and it isn't stored unless no other is left.
*   **Off:** the same switch as Section 11.5.
*   **Known limits:** the 1 ms, 5 s and 200 ms are first values, to be measured. A receiver on Wi-Fi behind a router can look like one on a cable. One with pairing turned off that already knows this sender can't be told apart, and joins.

## 12. State machines

Timers are in Section 12.3. Any event not listed in a state is ignored. Ignored packets from the paired peer MUST be counted.

### 12.1 Sender

| State | Event | Action | Next state |
|---|---|---|---|
| any | process start | pick random epoch and generation | DISCOVERING |
| DISCOVERING | timer T_HELLO | send HELLO | DISCOVERING |
| DISCOVERING | CAPS (version accepted) | pair if unpaired; store formats; publish to the local audio system | READY |
| DISCOVERING | ERROR UNSUPPORTED_VERSION or NOT_PAIRED | report to user | DISCOVERING (stop HELLO to that MAC) |
| READY | first STATUS of this session | arm T_STATUS | READY |
| READY | audio to send and `max_packet` unknown | send PROBE | PROBING |
| READY | audio to send and `max_packet` known | send OPEN | OPENING |
| PROBING | PROBE_OK | set `max_packet` | OPENING (send OPEN) |
| PROBING | T_PROBE expired, fewer than 3 tries | resend PROBE | PROBING |
| PROBING | T_PROBE expired, third try | `max_packet` = 1,500 | OPENING (send OPEN) |
| OPENING | OPEN_OK for this generation | start cycle at position 0 | STREAMING |
| OPENING | T_OPEN expired, fewer than 5 tries | resend the same OPEN | OPENING |
| OPENING | T_OPEN expired, fifth try | — | FAULT |
| OPENING | ERROR | per Section 9.1 | per Section 9.1 |
| STREAMING | format or rate change | send OPEN with new generation | OPENING |
| STREAMING | no more audio to send | stop cycle; send CLOSE | CLOSING |
| STREAMING | CAPS with empty FORMATS | stop cycle | READY |
| STREAMING | STATUS with STATE IDLE, more than 300 ms after OPEN_OK | stop cycle (the receiver ended the stream) | READY |
| CLOSING | STATUS with STATE IDLE | — | READY |
| CLOSING | T_CLOSE expired | resend CLOSE | CLOSING |
| READY, PROBING, STREAMING, CLOSING | T_STATUS expired (armed) | stop cycle; hold rate offset | FAULT |
| FAULT | timer T_HELLO | send HELLO to the paired peer, unicast | FAULT |
| DISCOVERING, FAULT | another receiver takes the paired one's place (Section 11.5) | pair with it; tell the user | DISCOVERING |
| FAULT | STATUS or CAPS from paired peer | re-arm T_STATUS | READY |
| any but DISCOVERING | CAPS or STATUS with a new epoch | forget `max_packet` and version; treat as CAPS in DISCOVERING | READY |
| any | CAPS with changed FORMATS | update formats; if streaming and the current pair is gone, stop cycle | READY |

**Re-entering READY:** in READY, if the sender has audio to send, it moves on at once. So recovering from FAULT resumes a stream that was playing.

### 12.2 Receiver

| State | Event | Action | Next state |
|---|---|---|---|
| any | process start | pick random epoch; load pairing; open DAC | UNPAIRED if no pairing; IDLE, or NO_DAC if no DAC |
| UNPAIRED | HELLO (version supported) | send CAPS; pair with source MAC. A sender the user unpaired one by one (Section 11.3) gets ERROR `NOT_PAIRED` instead | IDLE (or NO_DAC); after NOT_PAIRED still UNPAIRED |
| UNPAIRED | HELLO (no common version) | send ERROR UNSUPPORTED_VERSION | UNPAIRED |
| IDLE, NO_DAC | HELLO from paired peer | send CAPS | same |
| IDLE | PROBE from paired peer | send PROBE_OK | IDLE |
| IDLE | OPEN, valid | prepare output; send OPEN_OK | STREAMING |
| IDLE | OPEN, invalid | send ERROR | IDLE |
| STREAMING | OPEN, same generation | send OPEN_OK | STREAMING |
| STREAMING | OPEN, new generation, valid | drop buffered audio; reopen output if the format changed; send OPEN_OK | STREAMING |
| STREAMING | AUDIO | per Section 4.3 | STREAMING |
| STREAMING | SYNC, current generation, from the streaming peer | hold TARGET_LAG (Section 10.3) | STREAMING |
| STREAMING | CLOSE, current generation | play out queued audio; stop output | IDLE |
| STREAMING | no AUDIO for T_IDLE | stop output | IDLE |
| IDLE, STREAMING | DAC lost | stop output; send CAPS with empty FORMATS | NO_DAC |
| NO_DAC | DAC found | send CAPS with formats | IDLE |
| NO_DAC | OPEN | send ERROR NO_DAC | NO_DAC |
| any paired | timer T_STATUS_TX | send STATUS | same |
| any paired | HELLO, PROBE or OPEN from another MAC | send ERROR NOT_PAIRED (rate-limited) | same |
| any | formats changed | send CAPS | same |
| any | local unpair | forget peer | UNPAIRED |

### 12.3 Timers

| Timer | Side | Value | Purpose |
|---|---|---|---|
| T_HELLO | sender | 1 s | HELLO interval in DISCOVERING and FAULT |
| T_STATUS | sender | 500 ms | No STATUS for this long means the link is down. Armed only after the first STATUS of a session. It doesn't run in OPENING, for a receiver may send no STATUS while it opens its DAC, and counts afresh from OPEN_OK. A stream sent ahead lives longer (Section 10.4). |
| T_PROBE | sender | 200 ms | PROBE retry (3 tries in total) |
| T_OPEN | sender | 200 ms | OPEN retry (5 tries in total) |
| T_CLOSE | sender | 200 ms | CLOSE retry until STATUS shows IDLE |
| T_STATUS_TX | receiver | 100 ms ± 10 ms | STATUS interval |
| T_IDLE | receiver | 2 s | No audio for this long while streaming ends the stream; in a stream sent ahead, nothing left to play for this long (Section 10.4) |
| T_UPDATE | sender | 200 ms | UPDATE retry; after 10 s without an answer the user is told |
| T_UPDATE_RX | receiver | 10 s / 10 min | Without a new piece, or in all: the update is given up |
| — | receiver | 1 s | DAC retry interval in NO_DAC (informative) |

## 13. Conformance

| Level | Sender MUST | Receiver MUST |
|---|---|---|
| **Core** | Send `S16_LE` and `S32_LE` at 44,100 and 48,000 Hz when the receiver lists them. Implement Sections 2–12. | Accept every PCM format and rate its DAC accepts, list them in CAPS, and implement Sections 2–12. |
| **High-rate PCM** | Also send 88.2–768 kHz and 1,411.2 kHz (32× 44.1) and `S24_3LE` / `S24_LE`. | — (the receiver already lists what the DAC accepts) |
| **DSD** | Send `DSD_U32_BE` / `DSD_U32_LE` at word rates the receiver lists. | List native DSD formats the DAC accepts. |

An implementation states which levels it supports. A receiver that lists a pair in CAPS MUST accept a stream in it.

## 14. Security considerations

*   **HOST_ID and PAIR_ID** (Section 11.3) let a device that copies a paired peer's HOST_ID, or that a paired peer lets in, pair without the receiver's console. Like DEVICE_ID, they assume the link is the user's own.
*   **DEVICE_ID is not authentication.** Any device on the link can claim another's DEVICE_ID and take over its pairing (Section 11.1). Key-based pairing (planned) replaces it with a proof of a private key.
*   **No authentication or encryption.** ETA is designed for a single cable between two machines the user owns. Anyone who can send Ethernet frames on that cable can inject audio or control messages.
*   **Peer filtering:** after pairing, both sides MUST ignore packets from other addresses (MAC, or link-local IPv6 on the UDP binding), except as Section 12 says. Link-local scope keeps UDP packets on the local link.
*   **Bounds checks:** implementations MUST check every length field against the bytes received before reading, and SHOULD fuzz their parsers.
*   **Rate limit:** an implementation MUST NOT send more than one ERROR per second to the same peer (Section 7.3).
*   **Updates (Section 7.5):**
    *   Until the signature is checked, every byte is hostile: SYSTEM, header and pieces. Pairing doesn't help: a receiver pairs with whoever asks first, and addresses can be copied. No text or length from a header may be shown, stored or used before `eta_update_verify` passes, and then only its result, never the bytes again.
    *   The signature covers the header; the pieces are only trusted once the SHA-256 of what is on the card is the one in the header. Whoever writes the card MUST check the signature itself, and not rely on the network program.
    *   The check after writing MUST read the card itself, not a copy the system still has in memory. A system that can't do that says so in its documents.
    *   The signing step MUST know the version published before and refuse a jump (another first number, or the second more than one higher) unless told that it is meant.
    *   A sender checks `SYSTEM` with `eta_system_parse` before it shows it.
    *   A sender checks the form of `OTHER_SYSTEM` (Section 7.5) before it shows it.
    *   Anyone who can pair can ask for a switch, but only to a system that is on the card already. The program that starts it MUST look at the card itself, and not rely on the network program.
*   **Least privilege (informative):** raw Ethernet access needs elevated privileges on most systems. Implementations SHOULD drop privileges after opening their network access.

## 15. Registration considerations

*   **Before version 1.0:**
    *   either an EtherType from the IEEE Registration Authority, or the OUI-extended EtherType `0x88B7` with a project OUI
    *   a UDP port from IANA, if the fallback binding becomes normative
*   **Until then:** `0x88B5` and port 47111 are for testing only.

## Appendix A. Hex examples

These examples show ETA packets only (no Ethernet header) unless noted.

*   **Values:**
    *   sender epoch `0x3A1F`, receiver epoch `0xC407`, generation `0x51E2`
    *   sender MAC `3c:06:30:aa:bb:cc`
*   **Format:** offsets in hex, 16 bytes per line.
*   **How they were made:** the bytes were produced by a script from the layouts above, and `tests/test_proto.c` checks each one byte for byte.

### A.1 HELLO (23 bytes)
```text
0000  57 46 01 10 1f 3a 0f 00 01 01 01 02 0a 53 74 75
0010  64 69 6f 20 4d 61 63
```
### A.2 CAPS (62 bytes)
```text
0000  57 46 01 11 07 c4 36 00 01 01 01 02 06 65 74 61
0010  2d 72 78 03 07 55 53 42 20 44 41 43 04 19 04 44
0020  ac 00 00 04 80 bb 00 00 04 00 77 01 00 04 00 ee
0030  02 00 10 20 62 05 00 05 02 00 23 06 01 01
```
### A.3 PROBE (shown at max_packet 64; real PROBEs are padded to the size under test) (64 bytes)
```text
0000  57 46 01 15 1f 3a 38 00 17 02 40 00 18 32 00 00
0010  00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00
0020  00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00
0030  00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00
```
### A.4 PROBE_OK (12 bytes)
```text
0000  57 46 01 16 07 c4 04 00 17 02 40 00
```
### A.5 OPEN (32 bytes)
```text
0000  57 46 01 12 1f 3a 18 00 07 02 e2 51 08 01 04 09
0010  04 44 ac 00 00 05 02 dc 05 0a 01 01 0b 02 f4 01
```
### A.6 OPEN_OK (24 bytes)
```text
0000  57 46 01 13 07 c4 10 00 07 02 e2 51 0c 04 e4 06
0010  00 00 0d 04 dc 00 00 00
```
### A.7 STATUS (86 bytes)
```text
0000  57 46 01 20 07 c4 4e 00 06 01 02 07 02 e2 51 16
0010  01 01 10 08 a8 ba 06 00 00 00 00 00 11 04 72 03
0020  00 00 12 04 2b 05 00 00 13 18 00 00 00 00 00 00
0030  00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00
0040  00 00 14 08 f4 01 00 02 13 02 23 02 15 08 f4 01
0050  f7 01 fd 01 0a 02
```
### A.8 CLOSE (12 bytes)
```text
0000  57 46 01 14 1f 3a 04 00 07 02 e2 51
```
### A.9 ERROR (35 bytes)
```text
0000  57 46 01 7f 07 c4 1b 00 20 02 02 00 01 01 01 21
0010  12 66 6f 72 6d 61 74 20 6e 6f 74 20 69 6e 20 43
0020  41 50 53
```
### A.10 AUDIO (Redbook sent as S32_LE: 16-bit samples shifted left 16; first packet, 2 of 23 frames shown) (40 bytes)
```text
0000  57 46 01 01 e2 51 17 00 00 00 00 00 01 00 00 00
0010  00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00
0020  00 00 e8 03 00 00 18 fc
```
### A.11 AUDIO (zero-frame packet) (24 bytes)
```text
0000  57 46 01 01 e2 51 00 00 b1 04 00 00 00 00 00 00
0010  74 67 00 00 00 00 00 00
```
### A.12 HELLO as a complete Ethernet frame (before FCS) (60 bytes)
```text
0000  ff ff ff ff ff ff 3c 06 30 aa bb cc 88 b5 57 46
0010  01 10 1f 3a 0f 00 01 01 01 02 0a 53 74 75 64 69
0020  6f 20 4d 61 63 00 00 00 00 00 00 00 00 00 00 00
0030  00 00 00 00 00 00 00 00 00 00 00 00
```

### A.13 Reading the OPEN example

```text
57 46            magic "WF"
01               version 1
12               type OPEN
1f 3a            sender epoch 0x3A1F
18 00            payload length 24
07 02 e2 51      GENERATION = 0x51E2
08 01 04         FORMAT = 0x04 (S32_LE)
09 04 44 ac 00 00   RATE = 44,100
05 02 dc 05      MAX_PACKET = 1,500
0a 01 01         PACKETS_PER_CYCLE = 1
0b 02 f4 01      CYCLE_US = 500
```

Check against Section 8.2: `max_due` = ceil(44,100 × 0.0005 × 1.0005) + 1 = 24 frames; 24 × 8 bytes = 192 ≤ 1,476, so one packet per cycle.

### A.14 Reading the STATUS example

```text
06 01 02                       STATE = 2 (STREAMING)
07 02 e2 51                    GENERATION = 0x51E2
16 01 01                       OUTPUT_RUNNING = 1
10 08 a8 ba 06 00 00 00 00 00  PLAYED_POS = 441,000 (10 s at 44.1 kHz)
11 04 72 03 00 00              OUTPUT_DELAY = 882 frames (20 ms)
12 04 2b 05 00 00              RING_LEVEL = 1,323 frames (30 ms)
13 18 (24 zero bytes)          COUNTERS all 0
14 08 f4 01 00 02 13 02 23 02  ARRIVAL_SUMMARY: p50 500, p99 512, p99.9 531, max 547 µs
15 08 f4 01 f7 01 fd 01 0a 02  WRITE_SUMMARY:   p50 500, p99 503, p99.9 509, max 522 µs
```

If the sender had sent frames up to position 443,205 when this STATUS arrived, the level is 443,205 − 441,000 = 2,205 frames = 50 ms, which is on target.

### A.15 Short frames

The zero-frame audio packet (A.11) is 24 bytes, and the HELLO (A.1) is 23 bytes. On the wire, both are padded to a 46-byte Ethernet payload (A.12 shows the HELLO). Receivers find the real length from the header (Section 2.3) and ignore the padding.

### A.16 SYNC (revision 1.9: hold a lag of 1.5 ms) (18 bytes)
```text
0000  57 46 01 18 1f 3a 0a 00 07 02 e2 51 24 04 60 e3
0010  16 00
```

### A.17 SET (revision 1.10: play on two DACs, `hw:CARD=Max,DEV=0` leading) (45 bytes)
```text
0000  57 46 01 17 1f 3a 25 00 1c 11 68 77 3a 43 41 52
0010  44 3d 4d 61 78 2c 44 45 56 3d 30 1c 10 68 77 3a
0020  43 41 52 44 3d 45 32 2c 44 45 56 3d 30
```
