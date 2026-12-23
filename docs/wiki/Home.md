# eAI

eAI (CMake project `EAI`, version 0.2.0) is the on-device AI layer of the
EmbeddedOS ecosystem: a C11 library set with a backend-neutral runtime
contract (`common/`), two runtimes (EAI-Min in `min/`, EAI-Framework in
`framework/`), model-format parsers (`formats/`), a CPU tensor backend
(`accel/`), a brain-computer-interface pipeline (`bci/`), platform adapters
(`platform/`) and an `eai` command-line tool (`cli/`).

The project is **experimental**. The default model runtime is a development
stub, several accelerator, connector and BCI parts are stubs or partial, and
it is not intended for production or safety-relevant use. The
[README status table](https://github.com/embeddedos-org/eAI/blob/master/README.md#status)
lists the state of each area.

This wiki is a navigation layer for [embeddedos-org/eAI](https://github.com/embeddedos-org/eAI). Source files on the `master` default branch remain authoritative for code, commands, policies, and release behavior.

## Start here

- [Getting Started](Getting-Started) — clone, build, run the tests and try the CLI.
- [Development](Development) — build options, test suites, CI checks and how pull requests are accepted.
- [Security](Security) — how to report a vulnerability.
- [FAQ](FAQ) — common questions.

## Source snapshot

- Default branch: `master`
- Source commit these pages were checked against: [`f90c374`](https://github.com/embeddedos-org/eAI/commit/f90c37462fadda3049cdc0fc137168d3c4d56891)
- Root project overview: [README](https://github.com/embeddedos-org/eAI/blob/master/README.md)
- Module reference: [CODE_STRUCTURE](https://github.com/embeddedos-org/eAI/blob/master/CODE_STRUCTURE.md)
- Contribution guidance: [CONTRIBUTING](https://github.com/embeddedos-org/eAI/blob/master/CONTRIBUTING.md)
- Security policy: [SECURITY](https://github.com/embeddedos-org/eAI/blob/master/SECURITY.md)

If a wiki statement and the source tree disagree, follow the source tree and open a documentation correction.
