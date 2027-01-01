# The player's network parts: where this is

Paused in the middle of slice 4. Delete this file when `remote` is finished.

**Finished, with tests in `oracle/player_net`:** `web`, `updates` (updates of the app and of a receiver) and `dates` (release dates).

**`remote` is unfinished.** `blood check` passes on Blood 0.0.30: `player` is granted `.Process`, `Shelf.of` types its `.None`, and
`std.enc.base64_str` is given `.Standard`. `link.blood` (key, names, lines) and `talk.blood` (messages) are written. Its own tests cover the packed library, the stored LZFSE stand-in, names from a key, lines, and a press.

Next:

1. `Squeeze.Stored` unpacks with Apple's LZFSE (`compression_decode_buffer`): checked on this Mac.
2. The logic of `Remote.swift`, `RemoteLibrary.swift` and `RemoteBell.swift`: nothing of it is here yet, neither the switch, `used` and the setting
   `iphoneRemote`, nor anything that listens.
3. Tests: the promises of 2.8.1's `tests/remote_test.swift`.

**Missing for an app:**

- βETA OS's public update key. `updates.get_update` checks ETA's signature after size and sum, and refuses every file without a key. In 2.8.1 only the
  receiver checks it. The key is nowhere in this repository. Decide: give the key, or leave the check to the receiver.
- Live layers on a Mac: `updates.Etad` (XPC and the status socket), `updates.Desk`, `dates.Engine` (`MetaEngine.swift`), and for the remote the
  listener with its pre-shared key, Bluetooth, Apple Music, JPEG and LZFSE.
- For the remote, in Blood: the library's albums (`Album.together`), and of `EtaPanel.swift` the play modes, the receivers to choose from and the line
  about trouble.
