# ETA Sender: advanced

[Back to the simple page](../README.md)

ETA's senders: what makes a computer's sound output go, unchanged, to an ETA receiver.

**To use ETA, download it from [ETA](https://github.com/etaaudio/ETA/releases/latest)**, which has the installers and ETA Player. This repository is for building.

- `linux/eta-send/`: the sender for Linux, also the core of the Windows one
- `mac/`: the ETA output (`Driver`), the service behind it (`Daemon`, `etad`) the `eta` command (`CLI`) and the settings panel ETA Player and BAE Player show (`App`)
- `windows/`: the Windows sender, the Speakers (ETA) driver and ETA Direct (ASIO)

**Uses:** [eta-protocol](https://github.com/etaaudio/eta-protocol), in the folder of that name. [A workflow](../.github/workflows/update-parts.yml) takes newer versions once they pass the tests here.
**Used by:** [ETA](https://github.com/etaaudio/ETA) and [BAE Sender](https://github.com/etaaudio/bae-sender).

```sh
git clone --recurse-submodules https://github.com/etaaudio/eta-sender && cd eta-sender
make -C linux                            # Linux: needs ALSA's headers (libasound2-dev)
make -C mac && make -C mac test-driver test-etad test-panel test-host
make -C windows                          # MSYS2 UCRT64
sh tests/run.sh
```

A sender playing to a receiver is tested in ETA, which has both. Report problems in [ETA's issues](https://github.com/etaaudio/ETA/issues). [MIT licence](../LICENSE); the Windows driver is built from a Microsoft sample and is under the [MS-PL](../windows/driver/LICENSE-MS-PL).
