# One release number

ETA, BAE Sender, ODE, Lyte OS, βETA OS and their parts (eta-protocol, eta-sender, eta-receiver, eta-player) share one release number: ETA 1.2.0 goes with BAE Sender 1.2.0, ODE 1.2.0 and so on. The first shared one is 1.1.0. The protocol's revision ([SPEC](https://github.com/etaaudio/eta-protocol/blob/main/docs/SPEC.md)) counts by itself, and so do the browser extensions.

*   **A shared release** has a new first or second digit, one no project has used yet, and starts here. Put the number in eta-protocol's `VERSION` first: the hourly *Update parts* takes it up into every project that links to it, together with the parts, once their tests pass. Then ETA gets its own `VERSION`, notes and tag. βETA OS doesn't link to eta-protocol, so its number is set by hand.
*   **One yes** from the owner covers the whole set. Each project is still released only when its own tests pass; until then its last release stays the latest.
*   **A fix in one project** raises only that project's last digit (1.2.1). The others stay where they are.
*   **Betas** are called after the release they lead to: `1.2.0-beta.1`. They come by themselves and need no yes.
*   The parts' commits in ETA's release are tagged with the number, without downloads.
