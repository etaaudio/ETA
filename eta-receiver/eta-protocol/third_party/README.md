# Other people's code, unchanged

| Folder | From | Version | Licence | Used for |
|---|---|---|---|---|
| `monocypher` | [LoupVaillant/Monocypher](https://github.com/LoupVaillant/Monocypher), `src/` and `src/optional/` | 4.0.3, commit `ab2b16dd619ad5f6979a4fbe69cfa324a6fcc35f` | BSD-2-Clause or CC0-1.0 | Ed25519 |
| `sha-2` | [amosnier/sha-2](https://github.com/amosnier/sha-2) | no releases; commit `565f65009bdd98267361b17d50cddd7c9beb3e6c` | Unlicense or 0BSD | SHA-256 |

Never edit these files: take a newer version whole, with its licence, and change this table. `git hash-object <file>` gives the same id as the file has at that commit.

**Why these.** Looked at on 2026-12-24:

| Ed25519 | Licence | Size | Kept up | A changed copy of a right signature (S + L) |
|---|---|---|---|---|
| **Monocypher 4.0.3** | BSD-2 or CC0 | 137 KB in 4 files | release June 2026; audited by Cure53 in 2020 | refused |
| orlp/ed25519 | zlib | 195 KB | last change 2022, no releases | **accepted**: only the top 3 bits of S are checked |
| libsodium 1.0.23 | ISC | many files and its own build | release December 2026 | refused, and keys of small order too |

- Monocypher has no SHA-256, so that is a second, 7 KB file.
- 4.0.3 mends a timing leak when *signing*. Don't sign with an older one.
- Monocypher accepts public keys of small order, for which anyone can forge. Keys are built in, so the one likely case is an empty slot: `eta_update_verify` skips an all-zero key.
- Build receivers with `-ffunction-sections` and `-Wl,--gc-sections`: only checking stays in, about 13 KB on arm64, and nothing that signs.
