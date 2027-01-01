----------------------- MODULE MacLocalDac -----------------------
(*
 * Formal model of ETA Player's local-output DAC lifecycle
 * (eta-player/mac/App/Output.c): hog, physical format, IO callback.
 *
 * This path is used when Play To is a Mac output instead of a receiver.
 * There is no pairing and no held OPEN here. Unpair applies to the
 * receiver path modeled in MacSenderLifecycle.tla.
 *
 * Sync commit:
 *   eta-player: dc49f8ad6dd9d0f3d8f2e76ad53efdc3f73341f3
 *)
EXTENDS Naturals, TLC

CONSTANTS Formats

NONE == "NONE"

VARIABLES
    hog,        \* D.hog (Output.c:232, 261)
    deviceFmt,  \* format set_format() applied (Output.c:280-316)
    songFmt,    \* S.q / S.out class the callback writes (Output.c:318-327)
    ioRunning,  \* AudioDeviceStart succeeded (Output.c:363)
    writing     \* callback is filling the device buffer

vars == <<hog, deviceFmt, songFmt, ioRunning, writing>>

Init ==
    /\ hog = FALSE
    /\ deviceFmt = NONE
    /\ songFmt = NONE
    /\ ioRunning = FALSE
    /\ writing = FALSE

\* take_device (Output.c:247-270)
TakeDevice ==
    /\ ~hog
    /\ hog' = TRUE
    /\ UNCHANGED <<deviceFmt, songFmt, ioRunning, writing>>

\* set_format before start (Output.c:280-316, 346-349)
SetFormat ==
    /\ hog
    /\ ~ioRunning
    /\ \E f \in Formats :
        /\ deviceFmt' = f
        /\ songFmt' = f
    /\ UNCHANGED <<hog, ioRunning, writing>>

\* play() starts the IO proc (Output.c:358-363)
StartIo ==
    /\ hog
    /\ deviceFmt /= NONE
    /\ ~ioRunning
    /\ ioRunning' = TRUE
    /\ UNCHANGED <<hog, deviceFmt, songFmt, writing>>

\* callback writes frames (Output.c:318-327)
CallbackWrite ==
    /\ ioRunning
    /\ ~writing
    /\ writing' = TRUE
    /\ UNCHANGED <<hog, deviceFmt, songFmt, ioRunning>>

CallbackDone ==
    /\ writing
    /\ writing' = FALSE
    /\ UNCHANGED <<hog, deviceFmt, songFmt, ioRunning>>

\* over() / play stop: AudioDeviceStop then give_back (Output.c:368-384, 238-244)
StopAndGiveBack ==
    /\ hog
    /\ ~writing
    /\ hog' = FALSE
    /\ deviceFmt' = NONE
    /\ songFmt' = NONE
    /\ ioRunning' = FALSE
    /\ writing' = FALSE

Next ==
    \/ TakeDevice
    \/ SetFormat
    \/ StartIo
    \/ CallbackWrite
    \/ CallbackDone
    \/ StopAndGiveBack

Spec == Init /\ [][Next]_vars

\* While the callback can write, the device is hogged and opened for the song format.
DacFormatSafe ==
    (ioRunning \/ writing) => (hog /\ deviceFmt = songFmt /\ deviceFmt /= NONE)

\* IO never runs without a hogged device.
IoImpliesHog ==
    ioRunning => hog

=============================================================================
