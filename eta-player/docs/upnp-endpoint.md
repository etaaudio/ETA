# Play To and LAN renderers

ETA Player keeps the ETA receiver as the default output. After the user installs the UPnP add-on, **Play To** also lists UPnP AV and OpenHome renderers on the LAN. This note is the interface for that listing on the Mac and on Windows. The player does not load the add-on yet.

## What the user sees

**Play To** already lists the ETA receiver and this computer's own outputs. With the add-on present, the same menu grows a third group of LAN renderers. Each row shows the renderer's friendly name. Choosing a row stops the current song, the same way choosing another output does today, because the next device may be louder.

Without the add-on, **Play To** stays as it is. The player never searches the LAN on its own.

The first version of this add-on plays the original file. It does not convert, dither, or apply crossfeed. Volume is the renderer's volume.

## Two shapes

The player could load `libeta_upnp` in process, the way the BAE add-on loads its DSP library. That is the smaller change. pupnp keeps process-wide state, so a fault in discovery would take the player with it, and a second UPnP user in the same process would fight over that state.

The player could instead start a helper, the way the Mac already starts a second ETA Player for this computer's outputs. The helper owns pupnp. The player talks to it with one command per line. A helper crash leaves the player running, and Mac and Windows can share the same commands.

This design uses the helper. The library in [etaaudio/eta-upnp](https://github.com/etaaudio/eta-upnp) stays the helper's engine. The player never calls pupnp.

## Add-on files

The add-on is a signed release on [eta-addons](https://github.com/etaaudio/eta-addons), tagged `eta-upnp-v<version>`. The release holds:

- the macOS helper, signed with ETA's key
- the Windows helper
- `SHA256SUMS`
- `SHA256SUMS.sig`

ETA Player checks the signature the same way it checks other add-ons from that repository. A download that fails the check changes nothing.

On the Mac the helper lives in `ETA/Add-ons`. On Windows it lives in `Add-ons` beside the player. Updates of the player leave that folder alone.

The library sources live in `etaaudio/eta-upnp`. The helper binary is built from those sources and published only as a signed add-on.

## Helper commands

The player starts the helper with no arguments. Each command is one line. Each answer is one line of JSON.

| Command | Answer |
|---|---|
| `list` | `{"ok":true,"renderers":[{"id":"...","name":"...","kind":"openhome"}]}` |
| `play <id> <path>` | `{"ok":true}` after the renderer has the URI |
| `pause` | `{"ok":true}` |
| `resume` | `{"ok":true}` |
| `stop` | `{"ok":true}` |
| `seek <seconds>` | `{"ok":true}` |
| `volume <percent>` | `{"ok":true}` |
| `status` | `{"ok":true,"state":"playing","position":12,"volume":40}` |

`id` is the renderer's UDN. `kind` is `openhome` or `av`. `state` is `stopped`, `playing`, `paused`, or `busy`. A failure is `{"ok":false,"error":"..."}`.

The helper maps these commands onto `eta_upnp_search`, `eta_upnp_play_file`, and the transport calls in `eta_upnp.h`. Discovery prefers OpenHome when the device has a Playlist service, and uses UPnP AV otherwise. The helper serves the original file over HTTP.

`list` may take a few seconds. The player asks off the UI thread, the same way **Play To** already refreshes this computer's outputs.

## Player state

The player keeps one chosen endpoint:

- none, meaning the ETA receiver
- a local output, as today
- a LAN renderer, named by helper `id`

Choosing a LAN renderer stops the receiver or the local output first. Play, pause, seek, volume, and stop then go to the helper. If the helper is gone, the player says so and returns to the ETA receiver.

The Mac menu is `PlayTo` in `mac/App/PlayTo.swift`. The Windows menu is `panel_outs` in `windows/panel.c`. Both grow the renderer group from the same `list` answer. `FEATURES.md` gains a row only when both apps list the renderers.

## What this phase does not do

The player does not download the add-on yet. Receivers do not grow UPnP of their own. The helper does not browse a media server. Gapless play, cover art on the renderer, and conversion for a renderer that cannot play the file stay later work.
