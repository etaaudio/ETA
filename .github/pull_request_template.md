## What and why

## How it was tested

<!-- Commands run (tests/run.sh, tests/ci_loopback.sh, make -C eta-sender/mac test-driver test-etad) and any hardware runs: sender, receiver, DAC, results. -->

## Checklist

- [ ] Builds with `-Werror` on the platforms it touches; tests pass
- [ ] Protocol changes are in eta-protocol's `docs/SPEC.md` (and the design) first
- [ ] Follows the clean-room rules in PROVENANCE.md (no code from GPL projects, nothing from Diretta software)
- [ ] CHANGELOG.md updated under Unreleased, if user-visible
