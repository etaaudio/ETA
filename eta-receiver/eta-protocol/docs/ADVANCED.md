# ETA Protocol: advanced

[Back to the simple page](../README.md)

The part every ETA program shares: how ETA sends bit-perfect audio over Ethernet, written down and as C code.

**To use ETA, download it from [ETA](https://github.com/etaaudio/ETA/releases/latest).** This repository is for building ETA programs.

- [`docs/SPEC.md`](SPEC.md): the protocol
- [`docs/status-socket.md`](status-socket.md): how `eta-tui` and ETA Player talk to a running sender or receiver
- `common/`: packets, clocks, sample formats, the file decoder and the test signal, in C11; only `eta_update.c` needs anything else
- `tools/eta-mkfile.c`: makes test files
- [`docs/update.md`](update.md): the files receivers are updated with; `common/eta_update.c` checks them, `tools/eta-mkupdate.c` makes and signs them
- [`third_party/`](../third_party/README.md): the Ed25519 and SHA-256 code that needs

**Uses:** nothing.
**Used by:** [eta-sender](https://github.com/etaaudio/eta-sender), [eta-receiver](https://github.com/etaaudio/eta-receiver) and [Lyte OS](https://github.com/etaaudio/lyte-os).

A change here travels up by itself: each project looks for newer versions of what it links to, tests them, and takes them only when every test passes.

```
eta-protocol ─▶ eta-sender ───▶ ETA, BAE Sender
     ├────────▶ eta-receiver ─▶ ETA, ODE
     └────────▶ Lyte OS
```

```sh
sh tests/run.sh          # unit tests
sh tests/decode_test.sh  # the file decoder against the reference flac (needs flac)
```

Report problems in [ETA's issues](https://github.com/etaaudio/ETA/issues). The code is under the [MIT licence](../LICENSE), the specification under its [own terms](LICENSE-SPEC).
