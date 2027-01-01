# Phone remote screens

Swift screens for ETA Remote. Press rules stay in Blood on the session owner (`blood/remote`). These files follow the accepted phone defaults: the phone shows the right-side output menu, DSP modes without crossfeed detail, and Radio Browser search through the session owner. Siri can say which output row is current and does not change that menu.

The released phone app is [etaaudio/eta-remote](https://github.com/etaaudio/eta-remote). Copy:

- `App/ETARemote.swift`, `App/LibraryScreen.swift`, `App/RemoteLink.swift` into that app (`RemoteLink.swift` replaces the copy compiled from the `eta` submodule)
- `Activity/Shown.swift` into that app

The hidden iPhone Remote switch on the player stays until that phone app is released.
