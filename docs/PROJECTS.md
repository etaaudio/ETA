# Projects

Every ETA project, what it is for and what it builds on. To download something, start at [The ETA system](../README.md#the-eta-system).

**Builds on** means a link (git submodule) in that repository, at an exact version. Release numbers: [RELEASES.md](RELEASES.md).

## Parts

Shared code, nothing to install. A change here travels up to the projects that link to it.

| Project | What it is | Builds on |
|---|---|---|
| [eta-protocol](https://github.com/etaaudio/eta-protocol) | The protocol, and the C code every ETA program shares | nothing |
| [eta-usb](https://github.com/etaaudio/eta-usb) | What a USB DAC is and how to talk to it | nothing |
| [eta-sender](https://github.com/etaaudio/eta-sender) | The Mac, Windows and Linux senders | eta-protocol |
| [eta-receiver](https://github.com/etaaudio/eta-receiver) | The Linux receiver, `eta-setup` and `eta-tui` | eta-protocol, eta-usb |

## Apps

| Project | What it is | Status | Builds on |
|---|---|---|---|
| [ETA](https://github.com/etaaudio/ETA) (this one) | ETA Player, the installers and packages | released | eta-sender, eta-receiver |
| [BAE Sender](https://github.com/etaaudio/bae-sender) | BAE's tone controls on any Mac app, sent to ETA | released | eta-sender |
| eta-remote | An iPhone app that steers ETA Player on the Mac | in development, private for now | ETA |
| eta-library | A music library for ETA's players: covers by tempo and color, and search | in development, private for now; ETA Player doesn't use it yet | nothing |

## Receiver systems

Whole systems for a Raspberry Pi's SD card.

| Project | What it is | Status | Builds on |
|---|---|---|---|
| [ODE](https://github.com/etaaudio/open-design-endpoint-gentoo) | ETA, AirPlay, Roon and others, with a web page | released | eta-receiver |
| [Lyte OS](https://github.com/etaaudio/lyte-os) | ETA only, on a cut-down Linux | experimental | eta-protocol |
| [βETA OS](https://github.com/etaaudio/beta-os) | ETA only, on FreeBSD | research | eta-usb, Lyte OS |

## BAE

Sound tools that work without ETA.

| Project | What it is | Status |
|---|---|---|
| [BAE](https://github.com/etaaudio/bae) | A browser extension for YouTube and Spotify's web player | released |
| [Lyte](https://github.com/etaaudio/lyte) | Only BAE's Purist mode and codec choice. Not Lyte OS | released |
| [BAE VST3](https://github.com/etaaudio/bae-vst) | BAE's tone controls as a plugin | no release yet |

## Retired

| Project | Use instead |
|---|---|
| [eta-pi-image](https://github.com/etaaudio/eta-pi-image) | ODE |

## A new project

1.  **An idea starts as a design** in [`docs/designs`](designs), with a status at the top. No repository yet.
2.  **Code goes into the project it belongs to** ([where a change goes](../CONTRIBUTING.md#where-a-change-goes)).
3.  **It gets its own repository** only when people install it separately, or two projects need the same code.
4.  **The new repository has** a README that says what it is, its status and what it builds on; a license; and tests that run with one command.
5.  **Add it here**, and move it to Retired, with what to use instead, when it ends.
