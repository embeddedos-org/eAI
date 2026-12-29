# Continuous Integration

eAI's CI runs on GitHub Actions: sixteen workflows in `.github/workflows/`. A
set of shell scripts in `ci/`, four Dockerfiles in `ci/docker/` (plus the root
`Dockerfile` and `docker-compose.yml`) and `run_all_tests.py` let you
reproduce most of the builds locally. This page lists, for each workflow, its
triggers, its jobs, what it builds and tests, the secrets it reads, and how to
reproduce it on your own machine. It also covers each script and Dockerfile.
For secrets and Android setup, see [ci-secrets-setup.md](ci-secrets-setup.md).

## Source files

- `.github/workflows/*.yml`: 16 workflows
- `ci/build-all.sh`, `ci/build-linux-native.sh`, `ci/build-macos.sh`, `ci/build-windows.bat`, `ci/build-arm-cross.sh`, `ci/build-android.sh`, `ci/test-all.sh`, `ci/test-qemu-arm.sh`, `ci/test-docker-matrix.sh`
- `ci/docker/Dockerfile.alpine`, `Dockerfile.arm64`, `Dockerfile.asan`, `Dockerfile.clang`
- `Dockerfile`, `docker-compose.yml`: root image (stages `builder-base`, `test-runner`, `dev`) and the compose matrix
- `run_all_tests.py`: Python test runner
- `tests/CMakeLists.txt`: the CTest test set that most jobs run

## Overview

| Workflow | Triggers | Builds eAI? | Gates on test failure? |
|---|---|---|---|
| `ci.yml` (CI — eAI) | push to `master`, tags `v*`, PRs to `master` | yes | yes |
| `cross-platform-hal.yml` | PRs touching `platform/`, `accel/`, `formats/`, `common/`, `framework/`; pushes to `main`/`develop` touching those paths; manual | yes | only the native job is required by the gate |
| `codeql.yml` | push/PR to `main`, `master`, `develop`; Mondays 05:30 UTC | yes (for analysis) | n/a |
| `nightly.yml` | daily 02:00 UTC; manual | yes | yes |
| `weekly.yml` | Mondays 06:00 UTC; manual | yes | Valgrind job never fails (see below) |
| `release.yml` | tags `v*.*.*`, `v*.*.*-*` | yes | `validate` job |
| `sync-release-branch.yml` | tags `vX.Y.Z`, `vX.Y.Z-rc.N` | no | n/a |
| `qemu-test.yml` | daily 05:00 UTC; manual | no (EoSim only) | n/a |
| `simulation-test.yml` | daily 03:00 UTC; manual | no (EoSim only) | n/a |
| `eosim-sanity.yml` | daily 04:00 UTC; manual | no (EoSim only) | n/a |
| `book-build.yml` | `docs/book/**` changes (push to `master`/`main`, PRs), tags `v*`, releases; manual | no | n/a |
| `video-build.yml` | push to `master`/`main` touching `promo/**`; release published; manual | no | n/a |
| `deploy-pages.yml` | push to `master` touching `docs/site/**`; manual | no | n/a |
| `scorecard.yml` | Mondays 06:00 UTC; push to `main`/`master`; manual | no | n/a |
| `auto-assign.yml` | PR opened | no | n/a |
| `linked-issue.yml` | PR opened/edited/reopened/synchronize | no | n/a |

The default branch is `master`. `cross-platform-hal.yml` lists push branches
`main` and `develop` only, so pushes to `master` do not trigger it. It runs on
pull requests (any base branch) that touch the listed paths, and on manual
dispatch.

## Secrets

No workflow needs a repository secret for its default path. Secrets that are
referenced:

| Secret | Workflow | Used for | Effect if absent |
|---|---|---|---|
| `GITHUB_TOKEN` / `github.token` (automatic) | `release.yml`, `book-build.yml`, `video-build.yml`, `sync-release-branch.yml` | creating releases, uploading assets, updating the `release` branch | always present |
| `GPG_KEY`, `GPG_PASSPHRASE` | `release.yml` (step "Optional Linux GPG signing") | detached `.asc` signatures | step is meant to be skipped; see note below |
| `GOOGLE_CLOUD_SA_KEY`, `GOOGLE_CLOUD_PROJECT` | `cross-platform-hal.yml` (job `hal-android-ftl`) | Firebase Test Lab auth | job is disabled with `if: false` |

`release.yml` also needs `id-token: write` (granted in the file) for Sigstore
cosign keyless signing. `codecov/codecov-action@v4` in `ci.yml` is called
without a token. Whether uploads succeed without `CODECOV_TOKEN` depends on
the Codecov project settings (Unknown from the repository).

`docs/ci-secrets-setup.md` also describes Android signing secrets
(`ANDROID_KEYSTORE_*`, `ANDROID_KEY_*`) and Docker registry secrets
(`DOCKER_REGISTRY`, `DOCKER_USERNAME`, `DOCKER_PASSWORD`). No workflow in this
checkout references them. It does not mention `GPG_KEY` / `GPG_PASSPHRASE`.

## Workflows

### ci.yml: CI — eAI

Triggers: push to `master`, tags `v*`, pull requests to `master`.

| Job | Runner | What it does |
|---|---|---|
| `test-c` | ubuntu-22.04 | Installs `cmake ninja-build gcc-12 g++-12`. Configures with Ninja, `gcc-12`, `-DEAI_BUILD_TESTS=ON`, builds, runs `ctest --output-on-failure --no-tests=error`. A second build in `build-openbci` adds `-DEAI_BCI_OPENBCI=ON` and runs `ctest -R bci`. |
| `build-eipc` | ubuntu-22.04 | Checks out eAI into `eAI/` and `embeddedos-org/eIPC` at pinned SHA `70748b25ec05440cfa7a8ad886930478b02ad125` into `eipc/` (the top-level `CMakeLists.txt` adds `../eipc/sdk/c`). Configures with `-DEAI_EIPC_ENABLED=ON` and builds. No tests. |
| `test-python` | ubuntu-22.04, Python 3.11 | `pip install pytest pytest-cov numpy`; `python -m pytest tests/ -v --tb=short --cov=. --cov-report=xml`; uploads `coverage.xml` to Codecov with flag `eai`. |
| `build-arm` | ubuntu-22.04, needs `test-c`, `test-python` | Installs `gcc-arm-none-eabi`. Configures with `cmake/toolchains/toolchain-arm-cortex-m4.cmake` and `-DEAI_BUILD_TESTS=OFF`, builds, uploads `build/arm/**/*.a` as artifact `eai-arm` (90 days; fails if no files). |
| `release` | tags `v*` only, needs all above | Packs a source tarball `eai-<tag>-src.tar.gz` and creates a GitHub release with `softprops/action-gh-release@v2`. |

`release.yml` also runs on version tags and creates or updates the same
release, so a `vX.Y.Z` tag triggers two release-creating workflows.

Reproduce locally (Linux):

```sh
cmake -B build -G Ninja -DCMAKE_C_COMPILER=gcc-12 -DEAI_BUILD_TESTS=ON
cmake --build build --parallel
(cd build && ctest --output-on-failure --no-tests=error)

cmake -B build-openbci -G Ninja -DEAI_BUILD_TESTS=ON -DEAI_BCI_OPENBCI=ON
cmake --build build-openbci --parallel
ctest --test-dir build-openbci -R bci --output-on-failure --no-tests=error

pip install pytest pytest-cov numpy
python -m pytest tests/ -v --tb=short

# EIPC job: clone eIPC next to the eAI checkout as ../eipc
git clone https://github.com/embeddedos-org/eIPC ../eipc
git -C ../eipc checkout 70748b25ec05440cfa7a8ad886930478b02ad125
cmake -B build-eipc -G Ninja -DEAI_EIPC_ENABLED=ON && cmake --build build-eipc

# ARM job (needs arm-none-eabi-gcc)
cmake -B build/arm -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/toolchain-arm-cortex-m4.cmake -DEAI_BUILD_TESTS=OFF
cmake --build build/arm
```

The Python step needs `numpy`. Without it, collection of
`tests/unit/test_unit_core.py` fails (Verified locally).

### cross-platform-hal.yml: Cross-Platform HAL Tests

Triggers: `workflow_dispatch`; push to `main`/`develop` and any pull request,
in both cases only when `platform/**`, `accel/**`, `formats/**`, `common/**`
or `framework/**` changed. Concurrency cancels in-progress runs for the same
ref.

| Job | What it does | Can fail the gate? |
|---|---|---|
| `hal-native` | Matrix `linux-x64-gcc`, `linux-x64-clang` (ubuntu-latest), `macos-arm64` (macos-latest), `macos-x64` (macos-15-intel), both with `-DEAI_PLATFORM_MACOS=ON`, and `windows-x64-msvc`. Configures tests, accel, formats, min, framework and BCI ON, builds Release, runs `ctest -C Release --parallel 4`. Then runs the HAL test binaries one by one for log output (`|| true`). | yes, the only required job |
| `hal-qemu-arm64` | Cross-compiles with `aarch64-linux-gnu-gcc` (no toolchain file) and runs 7 test binaries under `qemu-aarch64 -L /usr/aarch64-linux-gnu`. Every run is `|| true`, so test failures do not fail the job. | no |
| `hal-android` | NDK r26d via `nttld/setup-ndk@v1`; `arm64-v8a`/API 26 (build only) and `x86_64`/API 30 (build, then run every test binary on an emulator via `reactivecircus/android-emulator-runner@v2`). Uses the NDK's `android.toolchain.cmake`, tests ON, CLI, framework and BCI OFF. The emulator step has `continue-on-error: true` and does not exit non-zero on failed tests. Uploads `eai_test_*` binaries for x86_64. | no |
| `hal-android-ftl` | Firebase Test Lab. `if: false`, never runs. Its run step only prints "Skipping — APK wrapper not yet implemented." | no |
| `hal-docker` | Builds and runs 5 images: root `Dockerfile` target `test-runner`, `ci/docker/Dockerfile.clang`, `.alpine`, `.asan`, `.arm64`. | no |
| `hal-container` | Builds inside `gcc:13` and `alpine:3.19` containers with `-DEAI_PLATFORM_CONTAINER=ON`, runs `ctest`. | no |
| `hal-mcu` | Build-only for `cortex-m4`, `cortex-m7`, `cortex-m0plus` toolchain files with CLI, framework, BCI, formats, tests OFF; prints `arm-none-eabi-size`. | no |
| `hal-gate` | Prints all results; exits 1 only if `hal-native` is not `success`. | n/a |

Reproduce locally: the native job is the standard build (see
[Local reproduction quick reference](#local-reproduction-quick-reference)).
The Docker jobs are `docker build -f <dockerfile> [--target test-runner] -t eai-test-x . && docker run --rm eai-test-x`,
or `ci/test-docker-matrix.sh`. The MCU jobs:

```sh
cmake -B build -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/toolchain-arm-cortex-m7.cmake \
  -DEAI_BUILD_TESTS=OFF -DEAI_BUILD_CLI=OFF -DEAI_BUILD_FRAMEWORK=OFF -DEAI_BUILD_BCI=OFF \
  -DEAI_HAL_THREAD=OFF -DEAI_HAL_FS=OFF -DEAI_HAL_NET=OFF -DEAI_BUILD_FORMATS=OFF
cmake --build build
```

Android: `ci/build-android.sh x86_64 30` builds a similar configuration but
with tests OFF.

### codeql.yml: CodeQL

Triggers: push and PR to `main`, `master`, `develop`; Mondays 05:30 UTC.
A single job `analyze` initialises CodeQL for `c-cpp`, builds with
`cmake -B build -DEAI_BUILD_TESTS=ON && cmake --build build --parallel`, and
uploads results (`security-events: write`). Not reproducible locally without
the CodeQL CLI. The build step is the standard build.

### nightly.yml: Nightly Regression

Triggers: daily 02:00 UTC; manual.

| Job | What it does |
|---|---|
| `native-build` | ubuntu-latest, windows-latest, macos-latest: `cmake -B build -DEAI_BUILD_TESTS=ON`, build Release, `ctest -C Release`. |
| `profile-builds` | For `smart-camera`, `industrial-gateway`, `robot-controller`, `mobile-edge`, `adaptive-edge`: `cmake -B build -DEAI_PROFILE=<p>` and build. **`EAI_PROFILE` is not read by any CMake file** (CMake reports it as an unused variable), so all five jobs build the same default configuration. `bci-assistive` is not in the matrix. |
| `sanitizers` | Debug build with `-fsanitize=address,undefined -fno-omit-frame-pointer -g` (C flags and exe linker flags), tests run with `ASAN_OPTIONS=detect_leaks=1:halt_on_error=1:abort_on_error=1`, `UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1`. |
| `report` | Always runs. Fails if any of the three jobs did not succeed. |

Reproduce the sanitizer job (Linux, GCC or Clang):

```sh
cmake -B build-san -DCMAKE_BUILD_TYPE=Debug -DEAI_BUILD_TESTS=ON \
  -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer -g" \
  -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined"
cmake --build build-san -j"$(nproc)"
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1:abort_on_error=1 \
UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 \
ctest --test-dir build-san --output-on-failure
```

Or use the `asan` compose service (`docker compose run --rm asan`), which is
close to this job but also sets `EAI_PLATFORM_CONTAINER=ON`.

### weekly.yml: Weekly

Triggers: Mondays 06:00 UTC; manual.

| Job | What it does |
|---|---|
| `full-build` | Same as nightly `native-build` on all three OSes. |
| `profile-builds` | Same no-op `-DEAI_PROFILE=` matrix as nightly. |
| `valgrind` | Debug build with tests, then runs every file matching `eai_test_*` or `test_*` under `valgrind --leak-check=full --show-leak-kinds=all --error-exitcode=1 --track-origins=yes`. Each run ends in `\|\| true`, so Valgrind errors are printed but **never fail the job**. |
| `report` | Fails if any job did not succeed. |

Reproduce Valgrind locally:

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Debug -DEAI_BUILD_TESTS=ON && cmake --build build -j"$(nproc)"
for t in build/tests/eai_test_*; do valgrind --leak-check=full --error-exitcode=1 "$t" || echo "FAIL: $t"; done
```

### release.yml: Release

Triggers: tags `v*.*.*` and `v*.*.*-*`. Permissions `contents: write`,
`id-token: write`.

| Job | What it does |
|---|---|
| `validate` | Standard build with tests and `ctest`. All build jobs need it. |
| `linux-build` | `x86_64-linux` (gcc), `aarch64-linux`, `arm-linux-gnueabihf`, `riscv64-linux` (apt cross compilers, `-DCMAKE_SYSTEM_NAME=Linux`, Release, no tests). Packages every `*.a` plus the `include/` trees of `common framework min bci platform accel formats` into `eai-<version>-<arch>.tar.gz`. |
| `macos-build` | `x86_64` on `macos-15-intel`, `arm64` on `macos-14`, `CMAKE_OSX_ARCHITECTURES` set. Tarball as above. |
| `windows-build` | `windows-latest`, `-A x64` and `-A ARM64`, Release. Packages `*.lib`/`*.a` and headers as `.tar.gz` and `.zip`. |
| `android-build` | NDK r26d, `arm64-v8a` and `armeabi-v7a`, API 26, `-DBUILD_SHARED_LIBS=ON`, tests and CLI OFF; packages every `*.so`. |
| `release` | Downloads all `eai-*` artifacts, writes `SHA256SUMS.txt`, generates CycloneDX and SPDX SBOMs (`anchore/sbom-action@v0`), signs each archive with `cosign sign-blob` (keyless, `*.sig.bundle`), optionally GPG-signs, creates the release with `gh release create` if missing (prerelease when the tag contains `rc` or `beta`), then attaches all files with `softprops/action-gh-release@v2`. |

Notes (Observed in the files, effects Inferred, not run):

- Every library target is declared `add_library(... STATIC ...)`, so
  `BUILD_SHARED_LIBS=ON` does not produce `.so` files. The Android tarballs
  are expected to be empty.
- The GPG step is guarded by `if: env.GPG_KEY != ''`, while `GPG_KEY` is
  defined in the same step's `env:`. A step's own `env` is not available
  when its `if:` is evaluated, so the step is expected to be skipped even
  when the secret is set.

Reproduce a Linux package locally:

```sh
cmake -B build -DCMAKE_C_COMPILER=aarch64-linux-gnu-gcc -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
mkdir -p staging/include staging/lib && find build -name '*.a' -exec cp {} staging/lib/ \;
for d in common framework min bci platform accel formats; do cp -r $d/include/* staging/include/; done
```

### sync-release-branch.yml

Triggers: tags matching `v[0-9]+.[0-9]+.[0-9]+` or
`v[0-9]+.[0-9]+.[0-9]+-rc.[0-9]+`. One job checks out the tagged commit and
uses `gh api` with `github.token` to force-update `refs/heads/release` to that
commit, creating the branch if it does not exist. The file says it mirrors
`embeddedos-org/.github/.github/workflows/sync-release-branch.yml`. Nothing to
reproduce locally. Do not push to `release` by hand.

### qemu-test.yml, simulation-test.yml, eosim-sanity.yml (EoSim)

These three workflows install EoSim version `3.0.2` (`EOSIM_VERSION`) with
the composite action `embeddedos-org/.github/.github/actions/install-eosim@master`
and exercise **EoSim's** platform definitions. None of them builds or runs
eAI code. Each `eosim run <platform> --headless` step accepts three outcomes:
QEMU executed and printed `PASSED` (exit 0); `QEMU NOT INSTALLED` with exit 2
(reported as SKIP); or the native engine's `NO FIRMWARE` with exit 2. Any
other result fails the step.

| Workflow | Schedule | Platforms | Extra steps |
|---|---|---|---|
| `qemu-test.yml` | daily 05:00 UTC | x86_64-linux, arm64-linux, riscv64-linux, stm32f4, raspi4, vexpress-a9, sifive_u, qemu-q35 | `eosim test`, `eosim artifact`, uploads `out/` as `qemu-sim-<platform>`; `eosim list && eosim doctor` on 3 OSes |
| `simulation-test.yml` | daily 03:00 UTC | x86_64-linux, arm64-linux, riscv64-linux, stm32f4, raspi4, esp32, nrf52 | `eosim list && eosim doctor` on 3 OSes |
| `eosim-sanity.yml` | daily 04:00 UTC | install on 3 OSes x Python 3.10/3.11/3.12; same 7 platforms; 3 "guest" runs | the gate requires only `install-validate` |

Reproduce: `pip install` EoSim per the composite action, then
`eosim run <platform> --headless --timeout 15` and `eosim doctor`. The action
is in another repository and is not documented here.

### book-build.yml: Build & Release Book PDF

Triggers: push to `master`/`main` touching `docs/book/**`; tags `v*`; PRs
touching `docs/book/**`; releases (`published`, `created`); manual.
Permissions `contents: write`.

Jobs: `validate` (counts lines, images and tables in `docs/book/book.md`;
skips the rest if the file is missing), `build-pdf` (pandoc 3.6.1 `.deb`,
Eisvogel template 2.4.0, TeX Live XeTeX packages, `--citeproc` with
`references.bib` and `cover.png` when present, output `<repo>-guide.pdf`),
`attach-to-release` (on release events or tags), `dev-release` (on push to
`master`/`main`, updates the `dev-latest` release), `summary`.

Reproduce: install pandoc 3.x, the Eisvogel template and TeX Live, then run
pandoc on `docs/book/book.md` from `docs/book/` with the arguments in the
"Generate PDF" step.

### video-build.yml: Build Promo Video

Triggers: push to `master`/`main` touching `promo/**`; release published;
manual. Installs `ffmpeg libcairo2-dev libpango1.0-dev` and
`manim==0.18.1 edge-tts mutagen`, runs `promo/generate_audio.py` (network
access needed for edge-tts), renders `promo_scene.py ProductPromo` with
Manim, merges audio with ffmpeg into `eAI_<version>_promo.mp4`, uploads it
(90 days) and attaches it to the release on release events.

Reproduce: `cd promo && python generate_audio.py && manim render -qh --format mp4 promo_scene.py ProductPromo`.

### deploy-pages.yml: Deploy Product Page

Triggers: push to `master` touching `docs/site/**`; manual. Uploads
`docs/site` unchanged as the Pages artifact and deploys it
(`pages: write`, `id-token: write`, environment `github-pages`). No build
step. Open `docs/site/index.html` in a browser to preview.

### scorecard.yml: OSSF Scorecard

Triggers: Mondays 06:00 UTC; push to `main`/`master`; manual. Runs
`ossf/scorecard-action@v2.4.0` with `publish_results: true` and uploads the
SARIF to code scanning.

### auto-assign.yml: Auto Assign PR

Trigger: PR opened. Assigns the PR to its author with
`actions/github-script@v7`. Skipped for PRs from forks (read-only token) and
for bot authors.

### linked-issue.yml: Linked issue policy

Trigger: PR opened, edited, reopened, synchronize. Calls the reusable
workflow `embeddedos-org/.github/.github/workflows/linked-issue-policy.yml`
pinned to SHA `9c70a2440f2cfca5551523fc0a18d7e77bf31ab3`. Read-only
permissions. The policy reads the PR's `closingIssuesReferences`, so link an
issue (for example `Closes #123` in the PR body). The grading logic lives in
the other repository.

## Scripts in ci/

All `.sh` scripts use `set -euo pipefail` and paths relative to the
repository root. Run them from the root.

| Script | Platform | What it does | Inputs |
|---|---|---|---|
| `ci/build-linux-native.sh` | Linux | Release build with min, framework, BCI, CLI, tests, accel, formats ON and `EAI_BCI_SIMULATOR=ON`, then `ctest --parallel $(nproc)`. | `BUILD_DIR` (default `build-linux`) |
| `ci/build-macos.sh` | macOS | Release build with all modules and tests, `-DEAI_PLATFORM_MACOS=ON`, then `ctest`. Uses `sysctl -n hw.ncpu`. | build dir fixed: `build-macos-<arch>` |
| `ci/build-windows.bat` | Windows (VS 2022+, CMake 3.16+) | `cmake -B build` with all modules and tests, `cmake --build build --config Release --parallel 4`, `ctest --test-dir build -C Release --parallel 4`. Exits with the failing step's error level. | none |
| `ci/build-all.sh` | Linux / macOS / MSYS | Linux: runs `build-linux-native.sh`; if `aarch64-linux-gnu-gcc` exists, builds `build-linux-arm64` with tests (not run); if `arm-none-eabi-gcc` exists, runs `build-arm-cross.sh`. macOS: `build-macos.sh`. MINGW/MSYS/CYGWIN: `cmd //c ci\build-windows.bat`. Other OS: exit 1. | none |
| `ci/test-all.sh` | Linux | Re-runs `ctest` in an existing build dir and prints the test count. Exits 1 if the dir is missing. | `BUILD_DIR` (default `build-linux`) |
| `ci/build-arm-cross.sh` | Linux + `arm-none-eabi-gcc` | Cortex-M4 MinSizeRel static libraries. | `BUILD_DIR` (default `build-arm`) |
| `ci/build-android.sh` | Linux + NDK | Android static libraries. | `$1` ABI (default `arm64-v8a`), `$2` API (default `26`), `ANDROID_NDK_HOME` (required) |
| `ci/test-qemu-arm.sh` | Linux + `qemu-user` + cross GCC | Builds (if the dir is missing) and runs each test binary under QEMU user mode. | `$1` = `aarch64` (default), `arm`, `riscv64` |
| `ci/test-docker-matrix.sh` | Docker with Compose v2 | Builds and runs compose services `gcc clang alpine asan arm64` sequentially, or with `--parallel`; prints a summary; `docker compose down` at the end; exits 1 on any failure. | optional `--parallel` first, then service names |

No workflow calls any script in `ci/`. The workflows inline equivalent
commands, so the scripts and workflows can drift apart. For example,
`ci/build-arm-cross.sh` builds fewer modules than the `ci.yml` `build-arm`
job.

```sh
bash ci/build-linux-native.sh
BUILD_DIR=build-linux bash ci/test-all.sh
bash ci/test-docker-matrix.sh --parallel gcc asan
```

```bat
ci\build-windows.bat
```

## Docker images

| Image | Base | Configure flags | Default command |
|---|---|---|---|
| `Dockerfile` target `builder-base` | `gcc:13-bookworm` | `BUILD_TYPE` (default Release), `EAI_ACCEL`, `EAI_FORMATS`, `EAI_BCI` build args; tests, min, framework, CLI, `EAI_PLATFORM_CONTAINER` ON | n/a |
| `Dockerfile` target `test-runner` | `debian:bookworm-slim` with test binaries copied from `builder-base` | as above | runs every `/eai/tests/eai_test_*` directly, fails if any fails. Image build runs `eai_test_common` as a health check. |
| `Dockerfile` target `dev` | `builder-base` | as above | `/bin/bash` |
| `ci/docker/Dockerfile.clang` | `ubuntu:24.04` + clang, lld | `CC=clang`, Release, all modules, tests, `EAI_PLATFORM_CONTAINER=ON` | `ctest --output-on-failure` |
| `ci/docker/Dockerfile.alpine` | `alpine:3.19` (musl) | Release, all modules, tests, `EAI_PLATFORM_CONTAINER=ON` | `ctest` |
| `ci/docker/Dockerfile.asan` | `gcc:13-bookworm` | Debug, `-fsanitize=address,undefined`, tests, `EAI_PLATFORM_CONTAINER=ON`; `ASAN_OPTIONS=detect_leaks=1:halt_on_error=1:print_stats=1` | `ctest` |
| `ci/docker/Dockerfile.arm64` | `gcc:13-bookworm` + `gcc-aarch64-linux-gnu`, `qemu-user` | cross-compiled with `aarch64-linux-gnu-gcc`, tests | runs every `/eai/build/tests/eai_test_*` under `qemu-aarch64` |

`EAI_PLATFORM_CONTAINER=ON` does not change what is compiled. The option is
declared in the top-level `CMakeLists.txt` but used only in the configure
summary message. Container detection at run time is done by
`eai_platform_is_container()` regardless.

`docker-compose.yml` defines services `gcc` (root `Dockerfile`, target
`test-runner`), `clang`, `alpine`, `asan`, `arm64` (with
`seccomp=unconfined`) and `dev` (target `dev`, mounts the checkout read-only
at `/eai/src`).

```sh
docker compose build gcc && docker compose run --rm gcc
docker compose run --rm asan
docker compose run --rm dev bash
```

## run_all_tests.py

```sh
python3 run_all_tests.py
```

Runs `pytest tests/unit tests/functional tests/performance tests/simulation -v`
and exits with pytest's return code. It runs only the Python tests, not the C
tests (use `ctest` for those), and needs `pytest` and `numpy` installed. CI
does not call it: `ci.yml` runs `python -m pytest tests/` directly, which
collects the same four directories (there are no Python test files directly
in `tests/`).

## Local reproduction quick reference

| To reproduce | Run |
|---|---|
| Main C job (`ci.yml` test-c, nightly/weekly native, release validate, CodeQL build) | `cmake -B build -DEAI_BUILD_TESTS=ON && cmake --build build --parallel && ctest --test-dir build --output-on-failure` |
| Same on Windows (MSVC) | `ci\build-windows.bat` |
| Python tests | `pip install pytest numpy && python -m pytest tests/ -v` |
| Sanitizers | the `cmake` lines under [nightly.yml](#nightlyyml-nightly-regression), or `docker compose run --rm asan` |
| musl / clang / ARM64 | `bash ci/test-docker-matrix.sh alpine clang arm64` |
| Cortex-M4 cross build | `bash ci/build-arm-cross.sh` (needs `arm-none-eabi-gcc`) |
| Android | `ANDROID_NDK_HOME=... bash ci/build-android.sh` |
| ARM Linux tests under QEMU | `bash ci/test-qemu-arm.sh aarch64` |

Verified for this page: on Windows with MinGW-w64 GCC and Ninja,
`cmake -DEAI_BUILD_TESTS=ON` built the tree, and
`ctest -R "platform|hal|cli_run"` passed 5 of 5. The full test suite, the
Docker images, the scripts and the cross builds were not run.

## Known gaps in the CI configuration

- `profile-builds` in nightly and weekly pass `-DEAI_PROFILE`, which does
  nothing.
- Weekly Valgrind, `hal-qemu-arm64` and the Android emulator step cannot fail
  their jobs (`|| true` / `continue-on-error`).
- `cross-platform-hal.yml` push triggers name `main`/`develop`, not `master`.
- `hal-gate` requires only `hal-native`. Docker, container, MCU and Android
  results are informational.
- `ci.yml` and `release.yml` both create a GitHub release for version tags.
- The EoSim workflows do not build or run eAI.
