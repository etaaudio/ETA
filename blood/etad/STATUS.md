# PAUSED (the user paused all of 2.B)
- Slices 1 to 7 are done. No mistake is planted anywhere, nothing of mine runs. The last full run of `oracle.etad`: 23 passed, 0 failed; `etad/play_tests.blood`: 12 passed.
- Slice 8 is half-written: `etad/mac/net.blood` (BPF, UDP, interfaces: transport_bpf.c) and `etad/mac/log.blood` (etad_log.h). `blood check etad/mac` is ok; they have NO tests yet,
  were never run, and nothing uses them. `etad/mac` is in workspace.blood. No C file: `@c_symbol` in an extern service gives the address of a `@c_fn` (tried: it compiles for the Mac).
- Next: tests for those two (filter, frames, UDP addresses, cutting the log), then DNS-SD (DNSServiceRefSockFD and ProcessResult, so no blocks), the sender's thread (mach_wait_until,
  time-constraint policy), the status socket on a thread of its own, AudioToolbox (`Codec`), the layers World/Wire/Stage over one Shared state, the control loop
  (std.sys.Poll, tick after `Control.period()`), etad_main.c's start, `etad/main`; last XPC on `etad.xpc` (needs are below).
- Not done at all: breaking the code on purpose to see the tests notice (all slices), a full `blood check`/`lint`/`test` of the workspace after the last changes, anything on a Mac.
- Changed in the shared library, to be taken over: `eta/decode/decode.blood` (`check`), `eta/clock.blood` (`Clock.fresh`).
- To compile for the Mac here: `blood build <main> --target aarch64-apple-darwin --emit ir -o out.ll`. I deleted my downloads for checking Apple's numbers (`../try/zig`, `../try/ref`).

1. text, JSON, peers, pairing, paths, the formats offered (json.c, peers.c, pairing.c, caps.c): done, 4 comparisons with the C
2. switching, joining, the trial of the defaults, updates, the other system (switch.h, update.c): done, 3 comparisons with the C
3. lossy songs at a multiple of their rate (eta_up.h): done, 1 comparison with the C
4. the shared memory (eta_shm.h: package `etad.shm`, no C) and the sender's cycle (sender.c: groups, pauses, dropouts, lead; the thread itself is slice 9): done, 2 comparisons with the C
5. songs sent ahead (ahead.c): done, 1 comparison with the C
6. the service's state machine, status, peers, interfaces, histogram, the socket's commands (control.c, json.c, status_sock.c's reply_for): done; every case of 2.8.1's switch_rig.h and test_switch_mac.c with the C beside it (10 tests: packets, log, files, answers all equal), 40,000 steps at random with ~290 restarts (1 test; 500,000 steps once by hand: no difference), and the DAC's clock measured, saved and restored (1 test)
7. the player `eta play` (source_test.c, decode.c without AudioToolbox and WMA): done, 12 tests with a pretend Mac whose time passes only in naps: every promise of test_play_pause.c, and songs sent ahead with pauses, skips, jumps and lost streams, sample by sample
8. the Mac's own parts (package `etad.mac`: BPF, UDP, DNS-SD, AudioToolbox, the sender's thread, the status socket, the log, etad_main.c): begun, see PAUSED. XPC last, on `etad.xpc`

THE SHARED MEMORY FOR THE DRIVER (agent `wma`): package `etad.shm`, one file: etad/shm/shm.blood (+ etad/shm/package.blood). Blood only, no C. It needs only `eta`. The driver maps what XPC gave it and calls `etad.shm.Shm.of(address, size)`, then `.get/.set/.count(Field)`, `.mark(Mark)`, `.write(at, bytes)`; all behind `needs { etad.shm.Region }`. Its offsets are tested against eta_shm.h in oracle/etad/sender_tests.blood. What the driver still needs and can add there: reading the offer (caps_seq) back.

Not mine any more: WMA (eta/wma, oracle/wma) and the `eta` command (etad/cli, oracle/etad_cli) are the other agent's. I had started neither: no files of them exist here.

PUBLIC FUNCTIONS CHANGED SINCE THE SNAPSHOT OF 03:40 (one line each, newest last)
- 03:40:33 etad.shm: `Shm.new()` gives a `Shm` and `fails { std.os.Errno }` (it was an `Option`); new `SHARED`: the size in whole pages, which is what is mapped and shared. The rest of etad.shm is as it was at 03:39:37. If your copy still has `etad/c/shm.c` or `etad.Region`, it is older than the package: take etad/shm/ again.
- 04:40 etad: `Player.stopping` is private: `Player.is_stopping()`. New: `Player.begin/keep/rest/close`, `Board.ns/cycle_us`, `Songs.stopped`, `Shown.name`; packages music.blood and play.blood. The `eta` command doesn't use any of these.

WHAT THE SERVICE NEEDS FROM `etad.xpc` (I have begun no XPC package of my own; only a throwaway test of blocks. Yours stands.)
The spec is etad_main.c (listen_on, on_plugin, on_cli, is_admin) and Shared/eta_xpc.h.
- Two listeners, Mach services from launchd: `com.etaaudio.etad` (the driver) and `com.etaaudio.etad.cli` (the command). XPC_CONNECTION_MACH_SERVICE_LISTENER. An event on a
  listener that is no connection: its description as text, for the log line `etad: <name> listener: <text> (not started by launchd?)`.
- On which queue: a serial dispatch queue for each service, and every peer of that service on the same one, as in 2.8.1: one request after the other. A handler may
  take seconds (an update file of 256 MB, opening songs from a NAS), so it must be neither the main queue nor the other service's. Requests may only wait, not get lost.
- How I would like to get them: `serve(name, handler)`, the handler being a Blood closure or service that runs on that queue for each dictionary, with a request
  that is gone (linear) once answered. It must be able to reach shared state (std.sync.Shared of my state). If a callback on a dispatch thread can't do that in Blood, then
  a blocking `next()` that a Blood thread of mine calls is as good: the callback only retains the message and its peer and queues them.
- Who calls: effective uid (xpc_connection_get_euid) and pid (xpc_connection_get_pid, for the log). Is that uid an administrator: uid 0, or a member of group 80 by
  mbr_uid_to_uuid, mbr_gid_to_uuid and mbr_check_membership; any error means no. Dropping a peer: xpc_connection_cancel, without an answer (a stranger that asks for the shared memory).
- Out of a request: string, bool, u64, double by key, each "not there" apart from empty or 0 for strings; an array of dictionaries by key (`files`, at most 200 are
  read; an entry that is no dictionary is passed over); a file descriptor by key (xpc_dictionary_dup_fd) from the request and from each dictionary in `files`: -1 or
  `.None` if there is none, mine to close, close-on-exec if you can. Strings can be any bytes: they must not be able to trap.
- Into an answer: string by key, u64 by key, and the shared memory: xpc_shmem_create(address, size) with my `Shm.address()` and `etad.shm.SHARED`. A request that asks for no answer
  (create_reply gives NULL) is no error: nothing is sent, and nothing is done.
- Requests of the driver: type `attach` -> `shmem` (shmem), `layout_version` (u64); anything else -> `error` "unknown request".
- Requests of the command, by `type`: `status` -> `json`; `histo_dump` -> `csv`; `pair_reset`; `play_start` (source, seed, format, rate, seconds, start, files[{fd, name}], or one fd and
  name); `play_stop`; `update` (fd, ask) -> `version` if ask; `switch` (system). All may answer `error`. No type: "no type".
- Who is let in is decided in my part, not in yours: status and histo_dump for anyone, the rest for administrators, the shared memory for root and _coreaudiod.
- At the end nothing has to be closed: the service leaves with exit().
