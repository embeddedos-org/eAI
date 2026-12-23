# Installation

eAI is built from source with CMake. The build produces static libraries and,
on host systems, the `eai` command-line program. This page covers what you need
on each host OS, how to configure and build, what `cmake --install` actually
installs, and the status of the other packaging files in the repository
(`conanfile.py`, `vcpkg.json`, `Dockerfile`, `docker-compose.yml`, and the
Python packaging under `bindings/python/`). Some of those files describe more
than the build currently delivers; the differences are called out below.

## Source files

- `CMakeLists.txt` — options, install rules
- `CMakePresets.json` — configure/build/test presets
- `cmake/toolchains/*.cmake`, `cmake/toolchain-arm-cortex-m4.cmake` — cross toolchains
- `conanfile.py`
- `vcpkg.json`
- `Dockerfile`, `docker-compose.yml`, `ci/docker/Dockerfile.{clang,alpine,asan,arm64}`
- `bindings/python/pyproject.toml`, `bindings/python/setup.py`, `bindings/python/eai/core.py`, `bindings/python/eai_bci/core.py`
- `.github/workflows/ci.yml`, `.github/workflows/cross-platform-hal.yml` — the host setups CI uses

## Prerequisites

Common to every host:

- CMake 3.16 or newer (`cmake_minimum_required(VERSION 3.16)`). Using
  `CMakePresets.json` needs a CMake that reads preset file version 6 (3.25+).
- A C11 compiler. The project is C only (`LANGUAGES C`), except that the OBJC
  language is enabled on Apple hosts.
- No third-party libraries are required for the default build. Optional
  external pieces: llama.cpp (`EAI_LLAMA_CPP=ON`) and the eIPC C SDK checked
  out at `../eipc` (`EAI_EIPC_ENABLED=ON`).

Per host, based on what CI installs:

| Host | Packages / tools | Notes |
|---|---|---|
| Linux (Debian/Ubuntu) | `cmake`, `gcc` (CI uses `gcc-12`) or `clang`, optionally `ninja-build` | Links `m` and `pthread`. CI also builds on Alpine (`build-base cmake linux-headers`). |
| macOS | Xcode Command Line Tools (Apple clang, which also provides the Objective-C compiler) and CMake | CI runs on `macos-latest` (arm64) and `macos-15-intel`. |
| Windows | Visual Studio 2022 with the C++ workload (the Windows presets use the `Visual Studio 17 2022` generator), or MinGW-w64 GCC with Ninja | Links `ws2_32` and `ntdll`. CI uses MSVC on `windows-latest`. A MinGW-w64 GCC + Ninja build was also checked for this page. |
| Cross: Cortex-M / RISC-V | `arm-none-eabi-gcc` or `riscv32-unknown-elf-gcc` | Bare-metal targets build libraries only; the CLI is turned off automatically. |
| Cross: Linux arm64 | `aarch64-linux-gnu-gcc` | Preset `linux-arm64-release`. |
| Cross: Android | Android NDK | CI uses the NDK's `build/cmake/android.toolchain.cmake` with `-DEAI_BUILD_CLI=OFF -DEAI_BUILD_FRAMEWORK=OFF -DEAI_BUILD_BCI=OFF`. |

## Building from source

Plain configure and build (any host):

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

With tests:

```sh
cmake -S . -B build -DEAI_BUILD_TESTS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

With a preset (the host condition in `CMakePresets.json` hides presets for
other OSes):

```sh
cmake --preset linux-x64-debug        # or windows-x64-debug, macos-arm64-release, ...
cmake --build --preset linux-x64-debug
ctest --preset linux-x64-debug
```

Cross-compiling for Cortex-M4 (as CI does):

```sh
cmake -B build/arm -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/toolchain-arm-cortex-m4.cmake \
  -DEAI_BUILD_TESTS=OFF
cmake --build build/arm
```

Build outputs, relative to the build directory: `common/libeai_common.a`,
`platform/libeai_platform.a`, `min/libeai_min.a`, `framework/libeai_framework.a`,
`bci/libeai_bci.a`, `models/libeai_models.a`, `accel/libeai_accel.a`,
`formats/libeai_formats.a` (`.lib` names with MSVC), `cli/eai` (or `eai.exe`),
and `tests/eai_test_*` when tests are on.

Option combinations that do not build (for example `EAI_BUILD_FRAMEWORK=OFF`
with the CLI on, or `EAI_BUILD_ACCEL=OFF` with formats on) are listed in the
build options reference, `docs/build-options.md`.

## What `cmake --install` installs

The top-level `CMakeLists.txt` has these install rules (using `GNUInstallDirs`):

| Installed item | Destination | Condition |
|---|---|---|
| `eai_common`, `eai_platform` | `${CMAKE_INSTALL_LIBDIR}` | always |
| `common/include/eai/*`, `platform/include/eai/*` | `${CMAKE_INSTALL_INCLUDEDIR}/eai` | always |
| `eai_accel` and `accel/include/eai/*` | `LIBDIR`, `INCLUDEDIR/eai` | `EAI_BUILD_ACCEL` |
| `eai_formats` and `formats/include/eai/*` | `LIBDIR`, `INCLUDEDIR/eai` | `EAI_BUILD_FORMATS` |
| Export set `eai-targets` as `eai-config.cmake` (namespace `eai::`) | `${CMAKE_INSTALL_LIBDIR}/cmake/eai` | always |

Example:

```sh
cmake --install build --prefix /opt/eai
```

A default build installed with this command produced exactly:

```
lib/libeai_common.a
lib/libeai_platform.a
lib/libeai_accel.a
lib/libeai_formats.a
lib/cmake/eai/eai-config.cmake
lib/cmake/eai/eai-config-release.cmake
include/eai/   (24 headers: common, platform HAL, accel.h, gguf.h, onnx.h)
```

Not installed: `eai_min`, `eai_framework`, `eai_bci`, `eai_models`, their
headers (`eai_min/`, `eai_fw/`, `eai_bci/`, `models.h`), the `eai` executable,
the profiles and the C++ binding headers. To use those from another project,
add eAI as a subdirectory (`add_subdirectory(path/to/eAI)`) and link the
targets directly, or copy the libraries and include directories yourself.

Consuming the installed package:

```cmake
find_package(eai CONFIG REQUIRED)   # finds lib/cmake/eai/eai-config.cmake
target_link_libraries(myapp PRIVATE eai::eai_platform eai::eai_accel)
# The exported targets carry no include directory (see below), so add it:
get_filename_component(_eai_prefix "${eai_DIR}/../../.." ABSOLUTE)
target_include_directories(myapp PRIVATE "${_eai_prefix}/include")
```

The imported targets carry link dependencies and the `EAI_HAS_HOST_SOCKETS`
definition, but no `INTERFACE_INCLUDE_DIRECTORIES`. The modules use
`$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>`, but the top-level file only
runs `include(GNUInstallDirs)` after the `add_subdirectory` calls, so that
variable is still empty when the include directories are declared. Without the
extra `target_include_directories` line above, `#include "eai/eai_api.h"`
fails in the consumer. (This snippet was built and run against a local
install.)

The generated `eai-config.cmake` is the raw export file: there is no version
file, so `find_package(eai 0.2 ...)` with a version will not match. When eAI was
built with `EAI_EIPC_ENABLED=ON`, `eai::eai_common` references the eIPC
library target but the config file does not look for the eIPC package; this
case was not tested.

## Conan (`conanfile.py`)

The recipe (Conan 2 API, `from conan import ConanFile`) is named `eai`,
version `0.2.0`, with `CMakeToolchain`/`CMakeDeps` generators and
`cmake_layout`. It exports `CMakeLists.txt`, `common/`, `platform/`, `min/`,
`framework/`, `bci/`, `accel/`, `formats/`, `models/` and `cmake/` (not `cli/`,
`tests/`, `tools/`), and configures with tests and the CLI off.

| Recipe option | Default | Passed as |
|---|---|---|
| `shared` | `False` | `EAI_BUILD_SHARED` — has no effect, libraries are always static |
| `with_accel` | `True` | `EAI_BUILD_ACCEL` |
| `with_formats` | `True` | `EAI_BUILD_FORMATS` |
| `with_bci` | `True` | `EAI_BUILD_BCI` |

`package()` runs `cmake.install()`, so the package contains only what the
install rules above install. `package_info()` declares the libraries
`eai_common`, `eai_platform`, plus `eai_accel`, `eai_formats` and `eai_bci`
according to the options. `eai_bci` is listed but never installed, so with the
default `with_bci=True` a consumer gets a link error for it; set
`with_bci=False` or fix the recipe. `with_accel=False` with
`with_formats=True` does not build (see the build options reference).

```sh
conan create . -o "eai/*:with_bci=False"
```

This recipe was read but not run for this page.

## vcpkg (`vcpkg.json`)

`vcpkg.json` is a manifest with name `eai`, version `0.2.0`,
`"supports": "x64 | arm64"`, an empty `dependencies` list and six features
(`gguf`, `onnx`, `vulkan`, `coreml`, `bci`, `tools`). The repository has no
`portfile.cmake` or overlay port, and nothing maps the features to CMake
options. In practice the file does nothing for a build of eAI itself (it has
no dependencies to install), and eAI cannot be installed into another project
with vcpkg from this repository as it stands.

## Docker

`Dockerfile` is a multi-stage image for building and running the test suite in
a container:

| Stage | Base | What it does |
|---|---|---|
| `builder-base` | `gcc:13-bookworm` | Installs `cmake`, `make`; copies the tree to `/eai`; configures with `EAI_BUILD_TESTS=ON`, `EAI_BUILD_MIN/FRAMEWORK/CLI=ON`, `EAI_PLATFORM_CONTAINER=ON` and the build args below; builds. |
| `test-runner` | `debian:bookworm-slim` | Copies `build/tests/` to `/eai/tests/`, creates `/.eai-container-test`, runs `eai_test_common` during the image build, and by default runs every `/eai/tests/eai_test_*` binary and prints a pass/fail count (exit status non-zero if any fail). |
| `dev` | `builder-base` | Adds `gdb`, `valgrind`, `cppcheck`, `clang-format`, `git`; runs `ctest` during the image build; starts `/bin/bash`. |

Build arguments that are used: `BUILD_TYPE` (default `Release`), `EAI_ACCEL`,
`EAI_FORMATS`, `EAI_BCI` (default `ON`). The header comment also lists
`CC_COMPILER`, but no `ARG CC_COMPILER` exists and the declared
`builder-clang` stage (`llvm/clang:17`) is not used by any later stage, so the
image always builds with GCC.

```sh
docker build --target test-runner -t eai-test .
docker run --rm eai-test
docker build --target dev --build-arg BUILD_TYPE=Debug -t eai-dev .
```

The images are test images: nothing is installed with `cmake --install`, and
the `eai` CLI is built but not copied into `test-runner`. The CLI CTest
(`eai_cli_run_options_tests`) is not run by `test-runner`, which only executes
`eai_test_*` binaries.

`docker-compose.yml` defines a test matrix:

| Service | Build |
|---|---|
| `gcc` | `Dockerfile`, target `test-runner`, `BUILD_TYPE=Release` |
| `clang` | `ci/docker/Dockerfile.clang` (Ubuntu 24.04, `CC=clang`) |
| `alpine` | `ci/docker/Dockerfile.alpine` (Alpine 3.19, musl) |
| `asan` | `ci/docker/Dockerfile.asan` |
| `arm64` | `ci/docker/Dockerfile.arm64` (`seccomp=unconfined`) |
| `dev` | `Dockerfile`, target `dev`, interactive, mounts the checkout read-only at `/eai/src` |

```sh
docker compose up gcc
docker compose run dev bash
```

The `dev` service mounts the working tree at `/eai/src`, while the image's own
build lives in `/eai/build` from the copy made at image build time; edits in
the mounted tree are not rebuilt automatically.

## Python bindings

`bindings/python/` contains two pure-Python packages that call a C shared
library through `ctypes`:

- `eai` (`eai/core.py`, `platform.py`, `accel.py`) loads `libeai.so`,
  `libeai.dylib` or `eai.dll`. It searches `<repo>/build/`,
  `<repo>/build/common/`, then the directory in the `EAI_LIB_PATH` environment
  variable, and finally passes the bare name to `ctypes.CDLL` (system search
  path). `EAILib(lib_path=...)` accepts an explicit path.
- `eai_bci` (`eai_bci/core.py`, `pipeline.py`) loads `libeai_bci_shared.so`,
  `libeai_bci_shared.dylib` or `eai_bci_shared.dll`, searching
  `<repo>/build/bci/`, `<repo>/build/`, then `EAI_BCI_LIB_PATH`.
  `BciLib(lib_path=...)` accepts an explicit path.

There are two packaging descriptions in the same directory:

| File | Distribution name | Version | Build |
|---|---|---|---|
| `pyproject.toml` | `eai` | `3.0.1` | `scikit-build-core` backend; runs CMake on `../..` with `-DEAI_BUILD_SHARED=ON -DEAI_BUILD_ACCEL=ON -DEAI_BUILD_FORMATS=ON`, build type `Release` |
| `setup.py` | `eai-bci` | `0.2.0` | setuptools `find_packages()`; extras `numpy`, `plot` |

Because `pyproject.toml` declares a `[build-system]`, `pip install bindings/python`
uses scikit-build-core and ignores `setup.py`. The package `__init__.py` reports
`__version__ = "0.2.0"`, which differs from the `3.0.1` in `pyproject.toml`.

### Shared-library caveat

No target in this repository builds a shared library. `EAI_BUILD_SHARED` is
declared but unused, every `add_library` is `STATIC`, there is no target named
`eai` other than the CLI executable, and there is no `eai_bci_shared` target.
The install rules do not install any shared object either. As a result:

- `pip install` through `pyproject.toml` may run the CMake build, but it does
  not produce a `libeai`/`eai.dll` for the Python package to load.
- `import eai` succeeds (the modules only import `ctypes`), but creating
  `EAILib()` or calling `eai.eai_version()` raises `OSError` from
  `ctypes.CDLL` unless you supply a shared library yourself.
- Even with a self-built shared library, `EAIRuntime` calls
  `eai_api_runtime_create/load_model/destroy`, which are declared in
  `common/include/eai/eai_api.h` but not implemented anywhere in the tree.

To experiment with the bindings today you have to build a shared library
outside the provided CMake (for example by linking the static libraries into
a `.so`/`.dll` with your own CMake target) and point `EAI_LIB_PATH` /
`EAI_BCI_LIB_PATH` at it, or pass `lib_path=` explicitly. The `pip install`
path was not run for this page.

## Verifying a build

```sh
./build/cli/eai version
./build/cli/eai status
./build/cli/eai tools
ctest --test-dir build --output-on-failure   # when built with EAI_BUILD_TESTS=ON
```

## Limitations

- Only four of the eight libraries, and no executable, are installed, and
  the exported targets have no include directories.
- No shared-library build exists, which blocks the Python bindings and any
  DLL-based use of `eai/eai_api.h`.
- The Conan recipe lists `eai_bci` without installing it; the vcpkg manifest
  has no port.
