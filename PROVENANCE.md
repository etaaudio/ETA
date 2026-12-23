# Provenance

Design item 3. Where the ideas in ETA came from, and the rules that keep it a clean-room design.

## Clean-room rules

1. **Diretta:** no contributor installs, runs, inspects, decompiles or packet-captures Diretta software or devices. Only public, high-level descriptions were read (what it does, not how its packets look). One throughput figure from the owner's own Diretta bandwidth screenshot was used to size the problem; nothing else from it.
2. **GPL projects** (e.g. BlackHole, ExistentialAudio, GPL-3.0): studied for ideas only. **No code is copied**, because ETA code is MIT. The Mac plug-in is written from scratch against Apple's `AudioServerPlugIn.h`.
3. **New contributions** must follow the same rules. If you have worked on a protocol ETA could be confused with, say so in your pull request.

## Ideas taken, and from where

| Source | What was taken (ideas only) |
|---|---|
| Public descriptions of Diretta | That a sender can pace small packets on a fixed short cycle to keep the receiver's load steady |
| BlackHole (GPL-3.0) | That a HAL plug-in can follow an outside clock by changing timestamp spacing in `GetZeroTimeStamp`; a ring indexed by sample time; the late-write check; testing a plug-in without `coreaudiod`; installer permissions |
| AES67, AVB/IEEE 1722, Dante, RAAT, NAA, squeezelite, UPnP | Considered and rejected (see the design's Alternatives); no protocol elements reused |
| libpcap `pcap-bpf.c` | How BPF descriptors are set up on macOS |
| Microsoft SimpleAudioSample (MS-PL) | **Code, not just ideas:** the Windows driver in `windows/driver/` (in eta-sender) is built from it and stays under the MS-PL with Microsoft's notices |
| Linux `tools/testing/selftests/net/psock_tpacket.c` | How a TPACKET_V2 ring is set up and walked |

## Sources consulted

*   **Apple:** `CoreAudio/AudioServerPlugIn.h` and the NullAudio sample driver (documentation only; not on the build machine, not copied); `AudioWorkIntervalCreate` and `os_workgroup`; Network framework `nw_ethernet_channel`; `bpf(4)`; XPC, notarytool and `pkgbuild` documentation.
*   **Linux:** ALSA PCM API; `Documentation/networking/packet_mmap.rst`; `Documentation/networking/timestamping.rst`; `PREEMPT_RT`, `isolcpus` and fair-server documentation.
*   **Jumbo frames:** [Jeff Geerling on Pi jumbo frames](https://www.jeffgeerling.com/blog/2020/setting-9000-mtu-jumbo-frames-on-raspberry-pi-os/); [Apple forums: RTL8156 MTU cap](https://developer.apple.com/forums/thread/821356); [MacRumors: 10GbE jumbo limit](https://forums.macrumors.com/threads/apple-10gbe-module-jumbo-frame-limit.2385587/).
*   **Standards:** RFC 2119 (requirement words); IEEE 802 local experimental EtherType `0x88B5`; NIST FIPS 203/204 (for the planned post-quantum pairing).

The project's design-review notes and early research are kept outside this repository.
