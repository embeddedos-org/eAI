# Cross-Compilation

eAI is plain C11 built with CMake, so cross-compiling means pointing CMake at
a cross compiler, either with one of the toolchain files in `cmake/` and
`cmake/toolchains/`, or by passing `CMAKE_C_COMPILER` and `CMAKE_SYSTEM_NAME`
directly (the approach `ci/test-qemu-arm.sh` and several workflows use). This
page lists every toolchain file and what it sets, what the top-level
`CMakeLists.txt` does differently for cross targets, and how to use the three
cross-build scripts in `ci/`. The toolchain files only select a compiler and
flags. None of them downloads a toolchain or sets a sysroot, so the compiler
must already be on `PATH`.

## Source files

- `cmake/toolchain-arm-cortex-m4.cmake`: legacy copy of the Cortex-M4 file
- `cmake/toolchains/toolchain-*.cmake`: eight toolchain files
- `CMakeLists.txt`: platform auto-detection for `WIN32`, `APPLE`, `ANDROID` and `CMAKE_SYSTEM_NAME STREQUAL "Generic"`
- `platform/CMakeLists.txt`: which HAL sources are compiled per host type; `EAI_HAL_THREAD`, `EAI_HAL_FS`, `EAI_HAL_NET`
- `CMakePresets.json`: presets that use toolchain files (`linux-arm64-release`, `cortex-m4-release`, `cortex-m7-release`)
- `ci/build-arm-cross.sh`, `ci/build-android.sh`, `ci/test-qemu-arm.sh`: the cross-build scripts

## What CMake changes for cross targets

The top-level `CMakeLists.txt` adjusts the `EAI_PLATFORM_*` options after the
toolchain is loaded:

| Condition | Effect |
|---|---|
| `WIN32` | `EAI_PLATFORM_LINUX=OFF`, `EAI_PLATFORM_WINDOWS=ON` |
| `APPLE` (macOS and iOS) | `EAI_PLATFORM_LINUX=OFF`, `EAI_PLATFORM_MACOS=ON`, `enable_language(OBJC)` |
| `ANDROID` | `EAI_PLATFORM_LINUX=OFF`, `EAI_PLATFORM_ANDROID=ON` |
| `CMAKE_SYSTEM_NAME STREQUAL "Generic"` (bare-metal) | `EAI_PLATFORM_LINUX=OFF`, `EAI_PLATFORM_BAREMETAL=ON`, `EAI_BUILD_CLI=OFF` |

These `EAI_PLATFORM_*` variables are only shown in the configure summary.
Apart from `EAI_PLATFORM_EOS`, no `CMakeLists.txt` turns them into sources or
compile definitions. What actually gets compiled into `eai_platform` depends
only on the `WIN32` / `UNIX` checks in `platform/CMakeLists.txt`:

| Target type | HAL sources compiled |
|---|---|
| `WIN32` | `src/hal/windows/*.c` (core, memory, thread, fs, net, timer) |
| `UNIX` (Linux, Android, macOS, iOS) | `src/hal/linux/core_linux.c`, `memory_linux.c`, `gpio_linux.c`, `src/hal/posix/timer_posix.c`, plus `thread_posix.c` / `fs_posix.c` / `net_posix.c` when `EAI_HAL_THREAD` / `EAI_HAL_FS` / `EAI_HAL_NET` are ON (all default ON) |
| `Generic` (neither `WIN32` nor `UNIX`) | none. Only the legacy files `platform.c`, `platform_linux.c`, `platform_windows.c`, `platform_container.c`, `eai_api_platform.c` |

Consequences for cross builds (Observed in `platform/CMakeLists.txt`):

- For bare-metal (`Generic`) targets, `EAI_HAL_THREAD=OFF`, `EAI_HAL_FS=OFF`
  and `EAI_HAL_NET=OFF` have no effect. They are only checked in the `UNIX`
  branch. CI and the presets pass them anyway.
- `platform/src/hal/baremetal/`, `freertos/`, `zephyr/`, `android/`, `macos/`,
  `ios/` and `container/` are not compiled by any `CMakeLists.txt`. Their code
  is also guarded by macros (`EAI_PLATFORM_BAREMETAL`, `EAI_PLATFORM_FREERTOS`,
  `EAI_PLATFORM_ZEPHYR`) that the build never defines. An Android build uses
  the Linux/POSIX HAL files.
- On Android, `pthread` is not linked (`if(NOT ANDROID)`), because the NDK
  provides pthreads in libc.

See [docs/porting-guide.md](porting-guide.md) for how to add and register a
backend.

## Toolchain files

All files are used as `-DCMAKE_TOOLCHAIN_FILE=<path>`. Paths relative to the
source tree work when you run `cmake` from the repository root, as CI does.

### Summary

| File | `CMAKE_SYSTEM_NAME` | Compiler | CPU / ABI flags | Used by |
|---|---|---|---|---|
| `cmake/toolchain-arm-cortex-m4.cmake` | Generic | `arm-none-eabi-gcc` | `-mcpu=cortex-m4 -mthumb -mfloat-abi=hard -mfpu=fpv4-sp-d16` | `docs/bci/getting_started.md` only |
| `cmake/toolchains/toolchain-arm-cortex-m4.cmake` | Generic | `arm-none-eabi-gcc` | same as above | `ci.yml` (build-arm), `cross-platform-hal.yml` (hal-mcu), `ci/build-arm-cross.sh`, preset `cortex-m4-release` |
| `cmake/toolchains/toolchain-arm-cortex-m7.cmake` | Generic | `arm-none-eabi-gcc` | `-mcpu=cortex-m7 -mthumb -mfloat-abi=hard -mfpu=fpv5-sp-d16` | `cross-platform-hal.yml` (hal-mcu), preset `cortex-m7-release` |
| `cmake/toolchains/toolchain-arm-cortex-m0plus.cmake` | Generic | `arm-none-eabi-gcc` | `-mcpu=cortex-m0plus -mthumb -mfloat-abi=soft` | `cross-platform-hal.yml` (hal-mcu) |
| `cmake/toolchains/toolchain-arm-cortex-m33.cmake` | Generic | `arm-none-eabi-gcc` | `-mcpu=cortex-m33 -mthumb -mfloat-abi=hard -mfpu=fpv5-sp-d16 -mcmse` | nothing in the repo |
| `cmake/toolchains/toolchain-riscv32.cmake` | Generic | `riscv32-unknown-elf-gcc` | `-march=rv32imc -mabi=ilp32` | nothing in the repo |
| `cmake/toolchains/toolchain-arm-cortex-a-linux.cmake` | Linux | `aarch64-linux-gnu-gcc` | none | preset `linux-arm64-release` |
| `cmake/toolchains/toolchain-android-ndk.cmake` | Android | CMake's built-in NDK support | `arm64-v8a`, API 26 | nothing in the repo |
| `cmake/toolchains/toolchain-ios.cmake` | iOS | Xcode default | `arm64`, deployment target 14.0 | nothing in the repo |

### Cortex-M4 (`toolchain-arm-cortex-m4.cmake`)

Sets:

- `CMAKE_SYSTEM_NAME Generic`, `CMAKE_SYSTEM_PROCESSOR arm`
- `CMAKE_C_COMPILER arm-none-eabi-gcc`, `CMAKE_CXX_COMPILER arm-none-eabi-g++`,
  `CMAKE_ASM_COMPILER arm-none-eabi-gcc`, and `CMAKE_AR`, `CMAKE_OBJCOPY`,
  `CMAKE_OBJDUMP`, `CMAKE_SIZE` to the matching `arm-none-eabi-*` tools
- `CMAKE_C_FLAGS_INIT`: `-mcpu=cortex-m4 -mthumb -mfloat-abi=hard -mfpu=fpv4-sp-d16 -ffunction-sections -fdata-sections -Wall -Wextra -Os`
- `CMAKE_EXE_LINKER_FLAGS_INIT`: `-Wl,--gc-sections -Wl,--print-memory-usage`
- `add_compile_definitions(EAI_BCI_MAX_CHANNELS=4 EAI_BCI_RING_SIZE=128)`. These
  override the defaults of 8 and 256 in `bci/include/eai_bci/types.h`, which
  are `#ifndef`-guarded.
- `CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER`, `..._LIBRARY ONLY`,
  `..._INCLUDE ONLY`, `..._PACKAGE ONLY`
- `CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY`, so CMake's compiler checks
  do not need to link a bare-metal executable

Requires: the GNU Arm Embedded toolchain on `PATH` (Debian/Ubuntu package
`gcc-arm-none-eabi`, as installed by CI). No linker script or startup code is
provided. The build produces static libraries only, because `Generic` also
turns off the CLI.

#### The duplicate Cortex-M4 file

`cmake/toolchain-arm-cortex-m4.cmake` and
`cmake/toolchains/toolchain-arm-cortex-m4.cmake` have identical settings.
`diff` shows one difference, the usage comment on line 2:

```
< # Usage: cmake -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-arm-cortex-m4.cmake ..
---
> # Usage: cmake -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/toolchain-arm-cortex-m4.cmake ..
```

The `cmake/toolchains/` copy is the one that CI, `ci/build-arm-cross.sh` and
`CMakePresets.json` use (`ci.yml` calls it "the canonical cmake/toolchains/
one"). The top-level copy is referenced only by `docs/bci/getting_started.md`.
Use the `cmake/toolchains/` path. A fix to one file is not applied to the
other automatically.

### Cortex-M7 (`toolchain-arm-cortex-m7.cmake`)

- `Generic` / `arm`; C, C++ and ASM compilers set to `arm-none-eabi-gcc` / `g++` / `gcc`
- `CPU_FLAGS`: `-mcpu=cortex-m7 -mthumb -mfloat-abi=hard -mfpu=fpv5-sp-d16`
- `CMAKE_C_FLAGS_INIT`: `${CPU_FLAGS} -ffunction-sections -fdata-sections -fno-common` (no `-O` level; `CMAKE_BUILD_TYPE` decides)
- `CMAKE_EXE_LINKER_FLAGS_INIT`: `-Wl,--gc-sections --specs=nosys.specs`
- Find-root modes PROGRAM NEVER, LIBRARY ONLY, INCLUDE ONLY

Unlike the M4 file it does not set `CMAKE_TRY_COMPILE_TARGET_TYPE`, `CMAKE_AR`,
or the BCI size macros. It relies on `--specs=nosys.specs` so that the
compiler-check test executable links.

### Cortex-M0+ (`toolchain-arm-cortex-m0plus.cmake`)

- `Generic` / `arm`; `arm-none-eabi-gcc` / `g++` (no ASM compiler set)
- `CPU_FLAGS`: `-mcpu=cortex-m0plus -mthumb -mfloat-abi=soft` (no FPU)
- `CMAKE_C_FLAGS_INIT`: `${CPU_FLAGS} -ffunction-sections -fdata-sections -fno-common -Os`
- `CMAKE_EXE_LINKER_FLAGS_INIT`: `-Wl,--gc-sections --specs=nosys.specs`
- Find-root modes PROGRAM NEVER, LIBRARY ONLY, INCLUDE ONLY

### Cortex-M33 (`toolchain-arm-cortex-m33.cmake`)

- `Generic` / `arm`; `arm-none-eabi-gcc` / `g++`
- `CPU_FLAGS`: `-mcpu=cortex-m33 -mthumb -mfloat-abi=hard -mfpu=fpv5-sp-d16`
- `CMAKE_C_FLAGS_INIT`: `${CPU_FLAGS} -ffunction-sections -fdata-sections -fno-common -mcmse`
- `CMAKE_EXE_LINKER_FLAGS_INIT`: `-Wl,--gc-sections --specs=nosys.specs`
- Find-root modes PROGRAM NEVER, LIBRARY ONLY, INCLUDE ONLY

`-mcmse` enables the ARMv8-M Security Extension (TrustZone) for compiling
secure-state code. eAI has no TrustZone-specific code. No workflow or preset
builds this target.

### RISC-V 32 (`toolchain-riscv32.cmake`)

- `Generic` / `riscv32`; `riscv32-unknown-elf-gcc` / `riscv32-unknown-elf-g++`
- `CPU_FLAGS`: `-march=rv32imc -mabi=ilp32` (integer, multiply, compressed; no FPU)
- `CMAKE_C_FLAGS_INIT`: `${CPU_FLAGS} -ffunction-sections -fdata-sections -fno-common -Os`
- `CMAKE_EXE_LINKER_FLAGS_INIT`: `-Wl,--gc-sections --specs=nosys.specs`
- Find-root modes PROGRAM NEVER, LIBRARY ONLY, INCLUDE ONLY

Requires a `riscv32-unknown-elf` GCC built with newlib. Distribution packages
often provide only `riscv64-unknown-elf-gcc`. That compiler can build rv32,
but this file names the `riscv32-` prefix explicitly. No workflow or preset
builds this target.

### ARM Cortex-A Linux, AArch64 (`toolchain-arm-cortex-a-linux.cmake`)

- `CMAKE_SYSTEM_NAME Linux`, `CMAKE_SYSTEM_PROCESSOR aarch64`
- `aarch64-linux-gnu-gcc` / `aarch64-linux-gnu-g++`
- Find-root modes PROGRAM NEVER, LIBRARY ONLY, INCLUDE ONLY
- No CPU flags, no `CMAKE_SYSROOT`, no `CMAKE_FIND_ROOT_PATH`

Requires: `gcc-aarch64-linux-gnu` (Debian/Ubuntu). Because this is a `UNIX`
target, the Linux/POSIX HAL is compiled and the CLI and tests can be built.
Run the tests with QEMU user mode (see `ci/test-qemu-arm.sh` below). Used by
the `linux-arm64-release` preset:

```sh
cmake --preset linux-arm64-release
cmake --build build/linux-arm64-release
```

### Android NDK (`toolchain-android-ndk.cmake`)

- `CMAKE_SYSTEM_NAME Android`, `CMAKE_SYSTEM_VERSION 26` (API level)
- `CMAKE_ANDROID_ARCH_ABI arm64-v8a`, `CMAKE_ANDROID_STL_TYPE c++_static`
- `CMAKE_ANDROID_NDK` is set from the `ANDROID_NDK_HOME` environment variable
  if it is defined

This file uses CMake's built-in Android support, not the NDK's own
`build/cmake/android.toolchain.cmake`. If `ANDROID_NDK_HOME` is not set,
CMake has to find the NDK by other means (for example `-DCMAKE_ANDROID_NDK=...`
or `ANDROID_NDK_ROOT`), otherwise configuration fails. ABI and API level are
fixed in the file. No script or workflow uses it: `ci/build-android.sh`,
`cross-platform-hal.yml` and `release.yml` all use the NDK's
`android.toolchain.cmake` instead.

```sh
export ANDROID_NDK_HOME=/path/to/android-ndk-r26d
cmake -B build-android -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/toolchain-android-ndk.cmake \
      -DEAI_BUILD_CLI=OFF -DEAI_BUILD_TESTS=OFF
```

(Not verified: no NDK on the machine this page was written on.)

### iOS (`toolchain-ios.cmake`)

- `CMAKE_SYSTEM_NAME iOS`, `CMAKE_OSX_DEPLOYMENT_TARGET "14.0"`, `CMAKE_OSX_ARCHITECTURES "arm64"`
- `enable_language(OBJC)`
- `set(EAI_HAL_GPIO OFF CACHE BOOL "" FORCE)`
- `set(EAI_BUILD_CLI OFF CACHE BOOL "" FORCE)`

Requires macOS with Xcode. No SDK path or code-signing settings are set. Notes:

- `EAI_HAL_GPIO` is not an option anywhere in the build, so setting it has no
  effect. On a `UNIX` target `gpio_linux.c` is still compiled. Its body is
  guarded by `#ifdef __linux__`, so it compiles to nothing on iOS.
- `platform/src/hal/ios/core_ios.m` is not added to any target.
- Calling `enable_language()` from a toolchain file is unusual. The top-level
  `CMakeLists.txt` already enables OBJC for every `APPLE` target. Whether this
  file configures cleanly with current CMake is Unknown: no workflow uses it,
  and it was not tested for this page.

## CMake presets that cross-compile

| Preset | Toolchain | Extra cache variables |
|---|---|---|
| `linux-arm64-release` (Linux hosts only) | `toolchain-arm-cortex-a-linux.cmake` | `CMAKE_BUILD_TYPE=Release`, `EAI_BUILD_TESTS=OFF` |
| `cortex-m4-release` | `toolchain-arm-cortex-m4.cmake` | `EAI_HAL_THREAD/FS/NET=OFF`, `EAI_BUILD_CLI/BCI/FRAMEWORK/FORMATS=OFF` |
| `cortex-m7-release` | `toolchain-arm-cortex-m7.cmake` | same as cortex-m4-release |

Only `cortex-m4-release` has a matching build preset. For the others run
`cmake --build build/<preset-name>`.

## Scripts

All three scripts are Bash, call `nproc`, and use paths relative to the
repository root (`cmake ..` from a build directory created in the current
directory), so run them from the repository root on Linux.

### `ci/build-arm-cross.sh`: Cortex-M4 static libraries

```sh
bash ci/build-arm-cross.sh                 # builds into ./build-arm
BUILD_DIR=out/m4 bash ci/build-arm-cross.sh
```

| Input | Default | Meaning |
|---|---|---|
| `BUILD_DIR` (env) | `build-arm` | build directory, created if missing |

Configures with `cmake/toolchains/toolchain-arm-cortex-m4.cmake`,
`CMAKE_BUILD_TYPE=MinSizeRel`, `EAI_BUILD_MIN=ON`, `EAI_BUILD_BCI=ON`,
`EAI_BCI_SIMULATOR=ON`, and `EAI_BUILD_FRAMEWORK`, `EAI_BUILD_CLI`,
`EAI_BUILD_TESTS`, `EAI_BUILD_ACCEL`, `EAI_BUILD_FORMATS`, `EAI_HAL_THREAD`,
`EAI_HAL_FS`, `EAI_HAL_NET` all OFF. It then builds and prints
`arm-none-eabi-size` for `libeai_common.a`, `libeai_platform.a`,
`libeai_min.a` and `libeai_bci.a`. Size failures are ignored (`|| true`).

Requires `arm-none-eabi-gcc` and `arm-none-eabi-size` on `PATH`.
`ci/build-all.sh` calls this script when `arm-none-eabi-gcc` is found. The
`ci.yml` build-arm job does not call it. That job configures the same
toolchain with only `-DEAI_BUILD_TESTS=OFF`, so it builds more modules
(framework, accel, formats) than the script does.

### `ci/build-android.sh`: Android NDK static libraries

```sh
export ANDROID_NDK_HOME=$HOME/Android/Sdk/ndk/26.1.10909125
bash ci/build-android.sh                    # arm64-v8a, API 26
bash ci/build-android.sh armeabi-v7a 24
bash ci/build-android.sh x86_64 30
```

| Input | Default | Meaning |
|---|---|---|
| `$1` | `arm64-v8a` | `ANDROID_ABI` |
| `$2` | `26` | `ANDROID_NATIVE_API_LEVEL` |
| `ANDROID_NDK_HOME` (env) | required | NDK root. The script exits 1 if it is unset or if `$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake` is missing. |

The build directory is `build-android-<ABI>` (not configurable). The script
uses the NDK's own `android.toolchain.cmake`, not
`cmake/toolchains/toolchain-android-ndk.cmake`. It sets `EAI_BUILD_MIN=ON`,
`EAI_BUILD_ACCEL=ON`, `EAI_BUILD_FORMATS=ON` and turns `EAI_BUILD_TESTS`,
`EAI_BUILD_CLI`, `EAI_BUILD_FRAMEWORK` and `EAI_BUILD_BCI` OFF, then lists the
resulting `*.a` files. The error message suggests installing the NDK with
`sdkmanager 'ndk;26.1.10909125'`. CI uses NDK `r26d`.

### `ci/test-qemu-arm.sh`: build for Linux/ARM and run tests under QEMU

```sh
sudo apt-get install qemu-user gcc-aarch64-linux-gnu
bash ci/test-qemu-arm.sh             # aarch64
bash ci/test-qemu-arm.sh arm         # 32-bit armhf
bash ci/test-qemu-arm.sh riscv64
```

| `$1` | QEMU binary | Compiler | Build dir | `QEMU_LD_PREFIX` |
|---|---|---|---|---|
| `aarch64` (default) | `qemu-aarch64` | `aarch64-linux-gnu-gcc` | `build-linux-arm64` | `/usr/aarch64-linux-gnu` |
| `arm` | `qemu-arm` | `arm-linux-gnueabihf-gcc` | `build-linux-armhf` | `/usr/arm-linux-gnueabihf` |
| `riscv64` | `qemu-riscv64` | `riscv64-linux-gnu-gcc` | `build-linux-riscv64` | `/usr/riscv64-linux-gnu` |

Behaviour:

1. Exits 1 for an unknown architecture, or if the QEMU binary or compiler is
   not on `PATH`. The error message suggests the apt package to install.
2. **Builds only if the build directory does not exist.** It does not use a
   toolchain file. It passes `-DCMAKE_C_COMPILER=<cc> -DCMAKE_SYSTEM_NAME=Linux
   -DCMAKE_SYSTEM_PROCESSOR=<arch>` with tests, accel, formats, min,
   framework and BCI ON. An existing directory is reused as-is, even a stale
   one or one from `ci/build-all.sh` (which also uses `build-linux-arm64`).
   Delete it to force a rebuild.
3. Runs every executable file directly in `<build>/tests/` (depth 1) with
   `$QEMU -L $QEMU_LD_PREFIX`, and writes output to
   `/tmp/qemu_test_out.txt`. A test counts as PASS on exit 0, SKIP on exit 127,
   otherwise FAIL, and `[FAIL]` lines are printed.
4. Prints a summary and exits 1 if any test failed.

The script runs test binaries directly, not through `ctest`, so CTest-only
tests such as `eai_cli_run_options_tests` (a `cmake -P` script) are not run.
No workflow calls this script. `cross-platform-hal.yml` (hal-qemu-arm64) and
`ci/docker/Dockerfile.arm64` do their own QEMU runs.

## Ad-hoc cross builds without a toolchain file

Several workflows cross-compile for Linux by passing the compiler directly,
which works because no sysroot is needed for eAI's dependencies (libc, libm,
pthread):

```sh
cmake -B build-arm64 \
  -DCMAKE_C_COMPILER=aarch64-linux-gnu-gcc \
  -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
  -DEAI_BUILD_TESTS=ON
cmake --build build-arm64 --parallel
```

`release.yml` builds `aarch64-linux-gnu`, `arm-linux-gnueabihf` and
`riscv64-linux-gnu` this way.

## Limitations

- No toolchain file sets a sysroot, and none provides a linker script,
  startup code or a board support package. MCU builds produce static
  libraries that you link into your own firmware project.
- No HAL backend is compiled for bare-metal or RTOS targets (see
  [What CMake changes for cross targets](#what-cmake-changes-for-cross-targets)).
- The M33, RISC-V 32, Android and iOS toolchain files are not exercised by
  any workflow. Their behaviour is unverified.
- None of the cross builds on this page were run for this document: the
  machine used had no `arm-none-eabi`, `aarch64-linux-gnu`, NDK or Xcode
  toolchain. The descriptions come from reading the files.
