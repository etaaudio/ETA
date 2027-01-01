# Update files

The file a receiver is updated with. `common/eta_update.h` reads and checks it.

## The file

`<system>-<version>.update`: a header of 180 bytes, then the system file. Nothing follows it: the file is exactly 180 + length bytes.

| Offset | Size | Field |
|---|---|---|
| 0 | 8 | magic `ETAUPD`, `0x00`, then the format version `0x01` |
| 8 | 16 | system, for example `beta-os`: `a`–`z`, `0`–`9` and `-` inside, padded with zeros, at most 15 characters |
| 24 | 16 | board, written the same way |
| 40 | 32 | version, padded with zeros, at most 31 characters |
| 72 | 4 | length of the system file, little-endian, not 0 |
| 76 | 32 | SHA-256 of the system file |
| 108 | 8 | which key: the first 8 bytes of the public key |
| 116 | 64 | Ed25519 signature (RFC 8032) over bytes 0–115 |

- **Versions:** `1.3.0` or `1.3.0-beta.1`: a word of `a`–`z`, a dot and a number. No leading zeros, at most 9 digits. A pre-release is older than its release; `beta.10` is newer than `beta.9`; words go by the alphabet.
- **Another layout** gets another format version, and older receivers refuse it.
- **Making one:** `tools/eta-mkupdate.c`.

## Sending one

SPEC.md, Sections 7.5 and 14 (revision 1.17).

## Open points

For the owner to decide:

1. **Old signed versions.** Anyone the Pi is paired with can install any signed version newer than the running one, also a pre-release that was withdrawn. Nothing can take a signature back. Ways out: another key for pre-releases that normal cards don't know, or a Pi on a release refuses pre-releases unless told otherwise.
2. **A stolen key.** Cards accept both keys until an update without the stolen one arrives, and the thief can be first.

Known and accepted: "keep" isn't signed. It shows that the network works, not that music plays.
