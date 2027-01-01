# eta-tui

The terminal status view for eta-rx, etad and eta-send. It reads their status sockets. It has no sender or receiver code of its own.

[eta-receiver](https://github.com/etaaudio/eta-receiver) links this repository at `tools/eta-tui`. ETA and ODE build it from that folder.

## Build

Rust 1.85 or newer.

```sh
cargo build --release --locked
cargo test --release --locked
```

A fake status server is in `mock_status.py`:

```sh
python3 mock_status.py --role sender /tmp/eta.sock
./target/release/eta-tui --socket /tmp/eta.sock
```

Under the [MIT licence](LICENSE).
