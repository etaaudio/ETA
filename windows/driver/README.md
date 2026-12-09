# ETA speaker driver (Windows)

A virtual audio device, **Speakers (ETA)**. Windows and its apps play into it; `eta-send --driver` reads exactly what was played and sends it to the receiver. The device's clock follows the DAC (`eta-send` sets its rate offset), so nothing is dropped, repeated or resampled.

- **Exclusive mode** (players with WASAPI exclusive output): bit-perfect, at any of 44.1–768 kHz and 1,411.2 kHz, as 16-bit, packed 24-bit, 24-in-32 or 32-bit.
- **Shared mode** (everything else): Windows' mix, at the format chosen in Sound settings → ETA → Properties → Advanced. Windows applies the volume slider in software; at 100% a source already in that format passes unchanged.
- `windows/drv-check.exe` checks it bit-perfect without any network: it plays the test signal into the device in exclusive mode and verifies what the driver hands back.

## Licence

Based on Microsoft's [SimpleAudioSample](https://github.com/microsoft/Windows-driver-samples/tree/main/audio/simpleaudiosample) (commit `bc62075`), under the **Microsoft Public License** ([LICENSE-MS-PL](LICENSE-MS-PL)). The files from the sample keep that licence and Microsoft's copyright notices; ETA's changes to them are under MS-PL too. New files (`Source/Main/eta.cpp`, `Source/Inc/eta.h`, `Source/Inc/eta_drv.h`) are MIT. The rest of ETA is MIT.

Changes from the sample: one speaker endpoint (no microphone), no volume or mute nodes, ETA's format list, a position clock driven by QPC times the rate offset (updated every 1 ms tick instead of each 10 ms notification), and the ring plus property set in `eta.cpp`.

## Build

Needs Visual Studio 2022 (Community is fine) with the **Windows Driver Kit** component, and WDK 10.0.26100. Build Tools alone lacks the kernel-mode toolset.

```bat
msbuild SimpleAudioSample.sln /p:Configuration=Release /p:Platform=x64
```

The package (`.sys`, `.inf`, `.cat`, test-signed) lands in `x64\Release\package`.

## Install (test-signed, development only)

A test-signed driver loads only with test signing on. Make a restore point first. Secure Boot must be off for test signing.

```bat
bcdedit /set testsigning on
shutdown /r /t 0
certutil -addstore -f Root x64\Release\package.cer
certutil -addstore -f TrustedPublisher x64\Release\package.cer
devcon install x64\Release\package\SimpleAudioSample.inf ROOT\ETA
```

`devcon` is in `C:\Program Files (x86)\Windows Kits\10\Tools\10.0.26100.0\x64`. Remove with `devcon remove ROOT\ETA`, then `pnputil /delete-driver <oemN.inf> /uninstall`. Distribution to other people needs an EV certificate and Microsoft attestation signing instead.

## Use

```bat
eta-send.exe --iface Ethernet --driver
```

Then pick Speakers (ETA) as the output in Windows or in the player.
