# Contributing to EAI

Thank you for your interest in contributing to the AI Layer!

## Getting Started

1. Open (or find) an issue in this repository that describes the change
2. Fork the repository
3. Create a feature branch: `git checkout -b feat/my-feature`
4. Make your changes
5. Run the build and tests locally
6. Submit a pull request against `master` whose description contains
   `Fixes #<issue number>` for that issue (see [Linked issue](#linked-issue))

## Development Setup

```bash
git clone https://github.com/embeddedos-org/eAI.git
cd eAI
cmake -B build -DEAI_BUILD_TESTS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

Deployment profiles (`smart-camera`, `industrial-gateway`, `robot-controller`,
`mobile-edge`, `adaptive-edge`, `bci-assistive`) are compiled into
`common/src/config.c` and selected at run time, not at build time. There is
no CMake option for them; passing `-DEAI_PROFILE=...` has no effect (CMake
reports it as an unused variable). To check a profile, use the CLI:

```bash
./build/cli/eai profile smart-camera
./build/cli/eai run --profile industrial-gateway
```

## CI Requirements

### Checks that run on pull requests

These workflows run on every pull request to `master`. Which of them are
marked "required" is set in the repository's branch protection, which is not
stored in this repository.

| Workflow / job | Platform | What It Validates |
|---|---|---|
| **CI — eAI / C/C++ Tests** | Ubuntu 22.04, GCC 12 | Default build with `EAI_BUILD_TESTS=ON`, `ctest --no-tests=error`; then a second build with `EAI_BCI_OPENBCI=ON` running the `bci` tests |
| **CI — eAI / Build with EAI_EIPC_ENABLED=ON** | Ubuntu 22.04, GCC 12 | Build with the eIPC C SDK checked out beside eAI (pinned eIPC commit) |
| **CI — eAI / Python Tests** | Ubuntu 22.04, Python 3.11 | `python -m pytest tests/` with coverage upload |
| **CI — eAI / Cross-compile ARM Cortex-M4** | Ubuntu 22.04, `gcc-arm-none-eabi` | Static libraries build with `cmake/toolchains/toolchain-arm-cortex-m4.cmake` (runs after the two test jobs) |
| **CodeQL / Analyze (C/C++)** | Ubuntu | CodeQL analysis of the C build |
| **Linked issue policy** | GitHub | The PR closes an issue in this repository (see below) |

Path-filtered workflows also run on pull requests that touch matching files:

- **Cross-Platform HAL Tests** (`.github/workflows/cross-platform-hal.yml`) —
  changes under `platform/`, `accel/`, `formats/`, `common/` or `framework/`.
  Native builds on Linux (GCC, Clang), macOS (arm64, x64) and Windows (MSVC),
  plus Linux arm64 under QEMU, Android NDK, Docker and container jobs.
- **Build & Release Book PDF** (`.github/workflows/book-build.yml`) — changes under `docs/book/`.

### Linked issue

`.github/workflows/linked-issue.yml` runs a shared policy check on every pull
request (opened, edited, reopened, synchronize). A human-authored pull request
must close an issue **in this repository** using a GitHub closing keyword in
its description, for example:

```
Fixes #123
```

Cross-repository links, plain mentions (`#123` without a keyword) and
placeholders do not satisfy the policy. The pull request template
(`.github/PULL_REQUEST_TEMPLATE.md`) has a "Closing issue" section for this
line.

### How to Verify Locally

Before submitting a PR, run what the `C/C++ Tests` job runs:

```bash
cmake -B build -DEAI_BUILD_TESTS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure --no-tests=error

# If you touched the OpenBCI adapter:
cmake -B build-openbci -DEAI_BUILD_TESTS=ON -DEAI_BCI_OPENBCI=ON
cmake --build build-openbci --parallel
ctest --test-dir build-openbci -R bci --output-on-failure

# Python suites (CI installs pytest, pytest-cov and numpy):
python -m pytest tests/ -v
```

On multi-config generators (Visual Studio) add `--config Release` to the build
and `-C Release` to `ctest`.

### Scheduled Regression (Informational)

Scheduled workflows are not run on pull requests but are monitored for
regressions:

- **Nightly Regression** (`nightly.yml`, daily) — native build and tests on
  Ubuntu, Windows and macOS; a "Profile" matrix; ASan + UBSan test run.
- **Weekly** (`weekly.yml`, Mondays) — full build and tests on the 3 OS
  platforms; a "Profile" matrix; Valgrind memcheck.
- **QEMU Simulation Test**, **Simulation Test** and **EoSim Sanity** workflows (daily).

Note: the "Profile" jobs in `nightly.yml` and `weekly.yml` pass
`-DEAI_PROFILE=<name>`, which the build ignores, so each of them is a default
build rather than a profile-specific one.

## Code Guidelines

### C Style

- **Standard:** C11 (`CMAKE_C_STANDARD 11`, required)
- **Warnings:** code should compile without warnings under `-Wall -Wextra`.
  The host build does not add these flags itself (only the Cortex-M4
  toolchain file does), so pass them yourself, for example
  `-DCMAKE_C_FLAGS="-Wall -Wextra"`. The one expected warning is the
  development-stub `#warning` from `framework/src/secure_boot.c`.
- **Platform guards:** All platform-specific code must be guarded:
  - `#ifdef _WIN32` for Windows-specific code
  - `#ifdef __APPLE__` for macOS-specific code
  - `#ifdef _MSC_VER` for MSVC compiler intrinsics
  - `#if defined(__GNUC__) || defined(__clang__)` for GCC/Clang builtins
- **Portability rules:**
  - No `__builtin_*` without MSVC fallback
  - No hardcoded Unix paths (`/tmp/`) — use `getenv("TEMP")` on Windows
  - Always `#include <stddef.h>` when using `size_t`
  - Always `#include <stdlib.h>` when using `getenv()`, `malloc()`, etc.
- **Include guards:** Use `#ifndef HEADER_NAME_H` / `#define` / `#endif`
- **Types:** Use `<stdint.h>` types (`uint32_t`, `int8_t`, etc.)

### Adding a Connector

Industrial connectors (MQTT, OPC UA, Modbus, CAN) are tables of function
pointers of type `eai_connector_ops_t`, declared in
`framework/include/eai_fw/connector.h`. There is no automatic registry: a
connector is used only where code adds it to an `eai_fw_connector_mgr_t`
with `eai_fw_conn_add()`. To add one:

1. Create `framework/src/connector_<name>.c` defining
   `const eai_connector_ops_t eai_connector_<name>_ops` (`name`, `type`,
   `connect`, `disconnect`, `read`, `write`, `subscribe`). Use
   `EAI_CONN_CUSTOM` unless a new `eai_connector_type_t` value is needed.
2. Declare it next to the built-in ones in
   `framework/include/eai_fw/connector.h`:
   `extern const eai_connector_ops_t eai_connector_<name>_ops;`
3. Add the source file to `add_library(eai_framework ...)` in
   `framework/CMakeLists.txt`.
4. To make it selectable from configuration (`connectors:` in a config file
   or a profile), add a branch for its name to the connector loop of the
   `run` command in `cli/src/main.c`, which maps names to ops with
   `eai_fw_conn_add(&conn_mgr, "<name>", &eai_connector_<name>_ops)`.
5. Add a test `tests/test_<name>.c` and register it in `tests/CMakeLists.txt`
   (`add_executable` + `add_test`) inside the `if(EAI_BUILD_FRAMEWORK)` block.

### Commit Messages

Follow [Conventional Commits](https://www.conventionalcommits.org/) in the
form `<type>(<scope>): <description>`, where the scope is usually the module
(`common`, `min`, `framework`, `bci`, `platform`, `accel`, `formats`, `cli`,
`ci`):

```
feat(framework): add OPC-UA connector for industrial gateways
fix(min): memory_lite LRU eviction on full store
docs(bci): add runtime integration guide
ci: add OpenBCI build to the C/C++ Tests job
chore: bump version to 0.2.0
```

Types used by the pull request template: `feat`, `fix`, `docs`, `style`,
`refactor`, `test`, `build`, `ci`, `perf` (plus `chore`).

### Pull Request Checklist

The pull request template (`.github/PULL_REQUEST_TEMPLATE.md`) asks for:

- [ ] Code compiles without warnings (`-Wall -Wextra -Werror` for C)
- [ ] All existing tests pass (`ctest --test-dir build --output-on-failure`)
- [ ] New tests added for new functionality (in `tests/`)
- [ ] Documentation updated if API changed
- [ ] Commit messages follow `<type>(<scope>): <description>`
- [ ] Branch is rebased on latest `master`
- [ ] Description contains `Fixes #<issue>` for an issue in this repository

Also keep platform-specific code behind `#ifdef` guards and avoid hardcoded
filesystem paths. Every file is owned by the maintainers listed in
`CODEOWNERS`, so a code-owner review is requested on every pull request.

## Reporting Issues

- Use GitHub Issues with the appropriate label (`bug`, `enhancement`, `question`)
- Include: OS, compiler version, CMake options, and full error output
- For build failures: attach the full CMake configure + build log
- Report security vulnerabilities privately as described in
  [SECURITY.md](SECURITY.md), not in a public issue

## License

By contributing, you agree that your contributions will be licensed under the MIT License.
