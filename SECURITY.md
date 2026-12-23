# Security

## The current state: no authentication, no encryption

ETA 0.1 (protocol version 1) has **no authentication and no encryption** (SPEC 14).

*   Anyone who can send Ethernet frames on the same link or network can **inject audio** into a receiver, or **send control messages** (open, close, pair) to either end.
*   Anyone on the link can **listen** to the audio.
*   A receiver **pairs every sender that asks** by default, up to 8, and a paired sender can interrupt the music. `pair_all = off` in `/etc/eta-rx.conf` pairs only the first by itself.
*   Pairing only filters by **MAC address**, which is trivial to copy.
*   On the Mac, any local process can attach to `etad`'s plug-in service and read the audio the device is playing (the code-signing check on that service is not in yet). The status sockets are limited to admins (`/var/run/eta/etad.sock`) and to group `eta` (`/run/eta-rx/eta-rx.sock`).

**Use it on a direct cable between machines you own, or a network you trust.** Do not use it on shared, public or untrusted networks, including shared Wi-Fi.

What is already in place: every length field is checked before reading, control messages are bounded, ERROR replies are rate-limited, the receiver drops audio from anyone but its paired sender before parsing it, `etad` drops root after opening its network devices, and the receiver runs as an unprivileged user with three capabilities.

## Planned

*   **Device identity as a key pair** (like SSH): the device ID is a fingerprint of the public key, pairing is trust-on-first-use with the peer's public key stored, and the fingerprint is shown in `eta-tui` for comparison.
*   **Hybrid post-quantum handshake:** signatures ML-DSA-65 (FIPS 204) with Ed25519; key exchange ML-KEM-768 (FIPS 203) with X25519. Secure unless both halves are broken.
*   **Encrypted, authenticated audio and control:** ChaCha20-Poly1305 per packet, with the sequence number as nonce and replay protection.
*   The XPC peer code-signing requirement on `etad`'s plug-in service.

These will be specified in eta-protocol's `docs/SPEC.md` before they are built, using vetted implementations only.

## Reporting a vulnerability

Please report privately through GitHub: **Security → Report a vulnerability** on this repository (private vulnerability reporting). Do not open a public issue. Include the version (`VERSION`), platform, and steps to reproduce. Known design gaps listed above don't need reporting.
