# Security

## The current state: no authentication, no encryption

The ETA protocol (version 1) has **no authentication and no encryption** (SPEC 14).

*   Anyone who can send Ethernet frames on the same link or network can **inject audio** into a receiver, or **send control messages** (open, close, pair) to either end.
*   Anyone on the link can **listen** to the audio.
*   A receiver **pairs every sender that asks** by default, up to 8, and a paired sender can interrupt the music. `pair_all = off` in `/etc/eta-rx.conf` pairs only the first by itself.
*   Pairing is **not authentication**. It recognises a sender by the device ID it sends, or else by its address (MAC or link-local IPv6). Anyone on the network can copy these and take over a pairing.
*   On the Mac, `etad` gives the audio the device is playing only to root and to the user that Core Audio's plug-ins run as (`_coreaudiod`). It doesn't check the program's code signature yet, so any program running as one of these can read it.
*   The status sockets are limited to admins on the Mac (`/var/run/eta/etad.sock`) and to group `eta` on Linux (`/run/eta-rx/eta-rx.sock`, `/run/eta-send/eta-send.sock`). An `eta-send` you start as yourself on Linux is only yours.

**Use it on a direct cable between machines you own, or a network you trust.** Do not use it on shared, public or untrusted networks, including shared Wi-Fi.

What is already in place: every length field is checked before reading, control messages are bounded, ERROR replies are rate-limited, the receiver drops audio from anyone but its paired sender before parsing it, `etad` drops root after opening its network devices, and the receiver runs as an unprivileged user with four capabilities (`CAP_NET_RAW`, `CAP_NET_ADMIN`, `CAP_SYS_NICE`, `CAP_IPC_LOCK`). `eta-rx` takes no updates over the network; for systems that do, update files are signed with Ed25519, and the receiver must check that before it uses anything in them (SPEC 14).

## Planned

*   **Device identity as a key pair** (like SSH): the device ID is a fingerprint of the public key, pairing is trust-on-first-use with the peer's public key stored, and the fingerprint is shown in `eta-tui` for comparison.
*   **Hybrid post-quantum handshake:** signatures ML-DSA-65 (FIPS 204) with Ed25519; key exchange ML-KEM-768 (FIPS 203) with X25519. Secure unless both halves are broken.
*   **Encrypted, authenticated audio and control:** ChaCha20-Poly1305 per packet, with the sequence number as nonce and replay protection.
*   The XPC peer code-signing requirement on `etad`'s plug-in service.

These will be specified in eta-protocol's `docs/SPEC.md` before they are built, using vetted implementations only.

## Reporting a vulnerability

Please report privately through GitHub: **Security → Report a vulnerability** on this repository (private vulnerability reporting). Do not open a public issue. Include the version (`VERSION`), platform, and steps to reproduce. Known design gaps listed above don't need reporting.
