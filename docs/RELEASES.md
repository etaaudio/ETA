# One release number

ETA, BAE Sender and the parts (eta-protocol, eta-sender, eta-receiver, eta-player) share one release number: ETA 1.2.0 goes with BAE Sender 1.2.0. The first shared one is 1.1.0. ODE, Lyte OS and βETA OS have their own numbers and releases, and take the parts they use when their tests pass. The protocol's revision ([SPEC](https://github.com/etaaudio/eta-protocol/blob/main/docs/SPEC.md)) counts by itself, and so do the browser extensions.

*   **A shared release** has a new first or second digit, one no project has used yet, and starts here. Put the number in eta-protocol's `VERSION` first: the hourly *Update parts* takes it up into the other parts, once their tests pass. ETA takes it only once, in its release pull request: `VERSION`, notes and all parts together. Until then its *Update parts* waits and names the parts that differ (`packaging/check-parts.sh`). Then comes the tag.
*   **One yes** from the owner covers the whole set. Each project is still released only when its own tests pass; until then its last release stays the latest.
*   **A fix in one project** raises only that project's last digit (1.2.1). The others stay where they are.
*   **Betas** are called after the release they lead to: `1.2.0-beta.1`. They come by themselves and need no yes.
*   The parts' commits in ETA's release are tagged with the number, without downloads.
