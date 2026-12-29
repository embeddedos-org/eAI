# Development

## Contribution source of truth

[CONTRIBUTING](https://github.com/embeddedos-org/eAI/blob/master/CONTRIBUTING.md)

Before proposing a change, also review the [README](https://github.com/embeddedos-org/eAI/blob/master/README.md) and [CODE_STRUCTURE](https://github.com/embeddedos-org/eAI/blob/master/CODE_STRUCTURE.md). Keep changes scoped, add tests appropriate to the affected behavior, and follow the repository's current automation and review requirements.

## Pull request requirements

- Target `master`.
- The description must close an issue **in this repository** with a GitHub
  closing keyword, e.g. `Fixes #123`. This is checked by
  `.github/workflows/linked-issue.yml`; cross-repository links and plain
  mentions do not count. The PR template has a "Closing issue" section for it.
- Commit messages follow `<type>(<scope>): <description>` (Conventional
  Commits), for example `fix(min): ...` or `docs(bci): ...`.
- `CODEOWNERS` assigns every file to the maintainers, so a code-owner review
  is requested on every pull request.

## Checks that run on pull requests

| Workflow / job | What it does |
|---|---|
| CI — eAI / C/C++ Tests | Ubuntu 22.04, GCC 12: default build with `EAI_BUILD_TESTS=ON` and `ctest --no-tests=error`; second build with `EAI_BCI_OPENBCI=ON` running the `bci` tests |
| CI — eAI / Build with EAI_EIPC_ENABLED=ON | Builds with a pinned eIPC checkout beside eAI |
| CI — eAI / Python Tests | `python -m pytest tests/` (Python 3.11) with coverage |
| CI — eAI / Cross-compile ARM Cortex-M4 | Static libraries with `cmake/toolchains/toolchain-arm-cortex-m4.cmake` |
| CodeQL / Analyze (C/C++) | CodeQL scan of the C build |
| Linked issue policy | Same-repository closing issue (see above) |

`Cross-Platform HAL Tests` (Linux GCC/Clang, macOS, Windows MSVC, Linux arm64
under QEMU, Android NDK, Docker) runs only when a pull request touches
`platform/`, `accel/`, `formats/`, `common/` or `framework/`. Nightly and
weekly regression, QEMU, simulation and EoSim workflows are scheduled and do
not run on pull requests.

## Build

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

Presets: `cmake --preset linux-x64-release` then
`cmake --build --preset linux-x64-release` (see `CMakePresets.json` for the
Linux, Windows, macOS, Cortex-M4/M7 and container presets).

Main options (defaults in parentheses): `EAI_BUILD_MIN` (ON),
`EAI_BUILD_FRAMEWORK` (ON), `EAI_BUILD_BCI` (ON), `EAI_BUILD_ACCEL` (ON),
`EAI_BUILD_FORMATS` (ON), `EAI_BUILD_CLI` (ON, forced off for bare-metal),
`EAI_BUILD_TOOLS` (OFF), `EAI_BUILD_TESTS` (OFF), `EAI_LLAMA_CPP` (OFF),
`EAI_EIPC_ENABLED` (OFF), `EAI_BCI_OPENBCI` (OFF), `EAI_PLATFORM_EOS` (OFF),
`EAI_HAL_THREAD` / `EAI_HAL_FS` / `EAI_HAL_NET` (ON). The README option table
explains each one.

Deployment profiles are compiled into `common/src/config.c` and selected at
run time (`eai profile <name>`, `eai run --profile <name>`). `-DEAI_PROFILE`
is not a CMake option and is ignored.

## Test

```bash
cmake -B build -DEAI_BUILD_TESTS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

- C unit tests: `tests/test_*.c`, registered in `tests/CMakeLists.txt`
  (31 CTest suites with default options, including a CMake-script test,
  `tests/test_cli_run_options.cmake`, for the CLI `run` options).
- Python suites: `tests/unit`, `tests/functional`, `tests/performance`,
  `tests/simulation`, run with `python -m pytest tests/ -v` or
  `python run_all_tests.py`. Most of them exercise Python reference code or
  stubs rather than the compiled C library.

On multi-config generators add `--config Release` to the build and
`-C Release` to `ctest`.

## Verification baseline

These pages were checked against `master` at [`f90c374`](https://github.com/embeddedos-org/eAI/commit/f90c37462fadda3049cdc0fc137168d3c4d56891). Re-check the source tree when that commit is no longer current.
