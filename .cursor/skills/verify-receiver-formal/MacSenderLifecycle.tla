----------------------- MODULE MacSenderLifecycle -----------------------
(*
 * Formal model of the Mac player's receiver stream: etad's control queue
 * and sender thread, plus the Linux receiver DAC that Mac session talks to.
 *
 * The Mac player has no receiver of its own. ETA Player talks to etad
 * (eta-player/eta-sender, the same pin as eta-sender). etad opens a stream
 * to eta-rx. Held OPEN (h.hold_n) lives only in eta-receiver; a Mac unpair
 * must stop the sender stream so that held OPEN is not left behind.
 *
 * Sync commit:
 *   superproject: 075433522bedc6e6bc5879b30d9b41c65b4a6bcc
 *   eta-player:   dc49f8ad6dd9d0f3d8f2e76ad53efdc3f73341f3
 *   eta-sender:   4fd94c52e856e73798f5d97de79dde2b79c451ce
 *   eta-receiver: c5f015f4c82d696522d794c539fe5906c377f794
 *
 * Covered source files:
 *   - eta-sender/mac/Daemon/control.c (same tree as eta-player/eta-sender)
 *   - eta-sender/mac/Daemon/sender.c
 *   - eta-sender/mac/Daemon/status_sock.c
 *   - eta-receiver/linux/eta-rx/helper.c (held OPEN / unpair on the receiver)
 *)
EXTENDS Naturals, TLC

CONSTANTS
    Formats,
    MaxGen

NONE == "NONE"
ValidGens == 1..MaxGen

VARIABLES
    \* control.c state (control.c:28-33, 40, 55)
    paired,         \* c.pr.paired
    st,             \* c.st
    openPending,    \* st = OPENING: OPEN sent, waiting OPEN_OK (control.c:2663-2666)
    fmt,            \* c.sp.wire / rate class
    gen,            \* c.sp.gen
    live,           \* c.sp.live published to the sender thread
    publishedFmt,   \* format in the last stream_publish
    \* sender.c stream_read() is a seqlock snapshot (sender.c:39-49): one cycle
    \* sees one published stream, never a torn live/format pair.

    \* Receiver half of a Mac session (helper.c hold_n / STREAMING)
    rxHold,         \* h.hold_n > 0 on the paired eta-rx
    rxStreaming,    \* receiver accepted this Mac's OPEN
    rxFmt,          \* DAC format the receiver opened
    dacOpen,

    badOpenOk

vars == <<
    paired, st, openPending, fmt, gen, live, publishedFmt,
    rxHold, rxStreaming, rxFmt, dacOpen,
    badOpenOk
>>

Init ==
    /\ paired = FALSE
    /\ st = "DISCOVERING"
    /\ openPending = FALSE
    /\ fmt = NONE
    /\ gen = 0
    /\ live = FALSE
    /\ publishedFmt = NONE
    /\ rxHold = FALSE
    /\ rxStreaming = FALSE
    /\ rxFmt = NONE
    /\ dacOpen = FALSE
    /\ badOpenOk = FALSE

\* Pair on first CAPS (control.c:1226-1233, 1331)
MacPair ==
    /\ ~paired
    /\ st \in {"DISCOVERING", "FAULT"}
    /\ paired' = TRUE
    /\ st' = "READY"
    /\ UNCHANGED <<openPending, fmt, gen, live, publishedFmt,
                   rxHold, rxStreaming, rxFmt, dacOpen, badOpenOk>>

\* start_probe then start_open (control.c:958-968, 1017-1043, 2653-2654)
MacOpen ==
    /\ paired
    /\ st = "READY"
    /\ ~live
    /\ \E f \in Formats, g \in ValidGens :
        /\ fmt' = f
        /\ gen' = g
        /\ st' = "OPENING"
        /\ openPending' = TRUE
    /\ UNCHANGED <<paired, live, publishedFmt,
                   rxHold, rxStreaming, rxFmt, dacOpen, badOpenOk>>

\* Receiver holds OPEN while its previous stream settles (helper.c:773-777)
RxHoldOpen ==
    /\ openPending
    /\ paired
    /\ ~rxHold
    /\ rxHold' = TRUE
    /\ UNCHANGED <<paired, st, openPending, fmt, gen, live, publishedFmt,
                   rxStreaming, rxFmt, dacOpen, badOpenOk>>

\* Receiver settled: held OPEN is replayed (helper.c:1384-1390)
RxSettleHold ==
    /\ rxHold
    /\ paired
    /\ rxHold' = FALSE
    /\ UNCHANGED <<paired, st, openPending, fmt, gen, live, publishedFmt,
                   rxStreaming, rxFmt, dacOpen, badOpenOk>>

\* OPEN_OK: begin_streaming publishes live (control.c:1967-1970, 1057-1095)
MacOpenOk ==
    /\ paired
    /\ st = "OPENING"
    /\ openPending
    /\ ~rxHold
    /\ st' = "STREAMING"
    /\ openPending' = FALSE
    /\ live' = TRUE
    /\ publishedFmt' = fmt
    /\ rxStreaming' = TRUE
    /\ rxFmt' = fmt
    /\ dacOpen' = TRUE
    /\ badOpenOk' = badOpenOk \/ ~paired
    /\ UNCHANGED <<paired, fmt, gen, rxHold>>

\* OPENING gives up after 5 tries (control.c:2663-2669)
MacOpenFail ==
    /\ st = "OPENING"
    /\ st' = "FAULT"
    /\ openPending' = FALSE
    /\ rxHold' = FALSE
    /\ UNCHANGED <<paired, fmt, gen, live, publishedFmt,
                   rxStreaming, rxFmt, dacOpen, badOpenOk>>

\* stop_stream / CLOSE (control.c:884-915)
MacClose ==
    /\ st = "STREAMING"
    /\ live
    /\ live' = FALSE
    /\ st' = "CLOSING"
    /\ rxStreaming' = FALSE
    /\ UNCHANGED <<paired, openPending, fmt, gen, publishedFmt,
                   rxHold, rxFmt, dacOpen, badOpenOk>>

MacCloseDone ==
    /\ st = "CLOSING"
    /\ st' = "READY"
    /\ UNCHANGED <<paired, openPending, fmt, gen, live, publishedFmt,
                   rxHold, rxStreaming, rxFmt, dacOpen, badOpenOk>>

\* Format change while streaming: stop, then a new OPEN (control.c:2671+)
MacFormatChange ==
    /\ st = "STREAMING"
    /\ live
    /\ \E f \in Formats :
        /\ f /= fmt
        /\ fmt' = f
        /\ live' = FALSE
        /\ st' = "READY"
        /\ rxStreaming' = FALSE
    /\ UNCHANGED <<paired, openPending, gen, publishedFmt,
                   rxHold, rxFmt, dacOpen, badOpenOk>>

\* unpair / control_pair_reset (status_sock.c:126-127, control.c:2900-2943)
\* leave() -> stop_stream() clears live; pairing cleared; DISCOVERING.
\* Receiver unpair (helper.c:1197-1200) clears h.hold_n for this session.
MacUnpair ==
    /\ paired
    /\ paired' = FALSE
    /\ live' = FALSE
    /\ openPending' = FALSE
    /\ st' = "DISCOVERING"
    /\ rxHold' = FALSE
    /\ rxStreaming' = FALSE
    /\ dacOpen' = FALSE
    /\ rxFmt' = NONE
    /\ UNCHANGED <<fmt, gen, publishedFmt, badOpenOk>>

MacFaultRecover ==
    /\ st = "FAULT"
    /\ paired
    /\ st' = "READY"
    /\ UNCHANGED <<paired, openPending, fmt, gen, live, publishedFmt,
                   rxHold, rxStreaming, rxFmt, dacOpen, badOpenOk>>

Next ==
    \/ MacPair
    \/ MacOpen
    \/ RxHoldOpen
    \/ RxSettleHold
    \/ MacOpenOk
    \/ MacOpenFail
    \/ MacClose
    \/ MacCloseDone
    \/ MacFormatChange
    \/ MacUnpair
    \/ MacFaultRecover

Spec == Init /\ [][Next]_vars

\* A live published stream carries the format etad opened (control.c:1090-1095).
\* sender.c stream_read() copies that publish under the seqlock.
StreamFormatSafe ==
    live => (publishedFmt = fmt /\ fmt /= NONE)

\* STREAMING is a paired Mac with a live published stream.
StreamingImpliesPaired ==
    st = "STREAMING" => (paired /\ live)

\* Unpaired: no live stream, no outstanding OPEN, no receiver hold from this Mac.
UnpairedHasNoStream ==
    ~paired => (~live /\ ~openPending /\ ~rxHold /\ ~rxStreaming /\ st = "DISCOVERING")

\* Outstanding OPEN or a held OPEN on the receiver belongs to a paired Mac.
HeldOpenBelongsToPaired ==
    (openPending \/ rxHold) => paired

\* OPEN_OK is never accepted while unpaired.
OpenOkSafe == ~badOpenOk

\* Receiver DAC format matches the stream the Mac opened.
DacFormatSafe ==
    (rxStreaming /\ dacOpen) => (rxFmt = fmt)

=============================================================================
