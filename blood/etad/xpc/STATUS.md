1. WMA (Wma.c, WmaTables.c: package `eta.wma`): done and taken over by the lead. 3 tests of its own, 5 comparisons with the C in oracle/wma (about 35 s in all): the same sound to the last bit. check, lint and tests are clean.
2. XPC (package `etad.xpc` in etad/xpc/): HALF-WRITTEN, no tests, nothing to take yet
3. the `eta` command (eta_main.c: package `etad.cli`): not started, etad/cli/ is empty; only read and planned

PAUSED on 31 December at the user's wish. No planted mistake is left, no program of mine runs.

WHERE XPC IS
- service.blood: the types and the service `Xpc`, both ends: ask, call/heard/hang_up; listen/next/caller/is_member/answer/refuse; text/number/real/flag/file/memory/item/free. Nearly settled; not yet told to `etad` or the driver's machine.
- mac.blood: the real one, all Blood, no C and no Objective-C: a block is laid out by hand (`Block`) and its function is a `@c_fn`; what XPC says goes through a pipe. It passed `blood check` on Linux and has NEVER RUN, neither on a Mac nor against a made-up libxpc. To be proved first: that XPC's own threads may call a `@c_fn`, and that the finalizer closes the pipe only after the last event.
- pretend.blood: another side made up by a test. It does NOT pass `blood check`: `Vec.remove` fails with std.NotFound, so line 85 needs `catch { std.NotFound {} => fail Unheard { why: "nobody is left" } }` and line 129 `(try s.answers.remove(0)).ok()`. There may be more behind these two.
- etad/xpc is in my copy's workspace.blood: take it out if the workspace has to pass before that is mended.

WHAT COMES NEXT
1. mend pretend.blood, then tell the lead the public functions of etad.xpc
2. a small libxpc in C under oracle/ (2.8.1's eta_main.c needs it on Linux anyway) and run mac.blood against it; a test for the Mac with an anonymous listener, which needs no launchd
3. etad/cli: one service for both ways to etad (socket and XPC), then oracle/etad_cli: 2.8.1's command and ours against the same pretend service. Replies are searched as text like the C does, so that nonsense gives the same words. 2.8.1's command has no timeouts.

FILES OF 1: eta/wma/ (asf, decoder, reader, tables, reader_tests, package), oracle/wma/ (all of it), and in workspace.blood the members "eta/wma" and "oracle/wma". No C outside oracle/.
API: `eta.wma.open(move file: Vec<u8>) -> Reader fails { Refused { why } }`; `Reader { rate, channels, frames }`, `.read(mut out: [f32], frames) -> u32`, `.seek(frame) -> bool`. Floats, as the C's; the Mac's decode.c makes 24 bits of them and plays mono on both sides: that is for whoever joins it to the player.

WHAT WAS COMPARED (Linux x86-64 only; not run on a Mac)
- 2.8.1's 7 test files, whole, 150 times damaged or cut each, read in pieces of any size and from anywhere; and 2.8.1's own 7 numbers for them
- 500 made-up files of every kind (versions, rates, block sizes, noise, packets of any form), whole and 6 times damaged each; frames longer than 64 KB
- once by hand: 112 files made with ffmpeg (wmav1, wmav2; 8 to 48 kHz), 10.3 million frames
- 14 planted mistakes: 12 noticed; one changed nothing that can be heard (code made simpler), for one a test was added

SPEED AND SIZE: a song of 5 minutes: C (-O2) 0.24 s, Blood (--release) 0.33 s. Lines without tables and tests: C 602 (long ones), Blood 1030.
