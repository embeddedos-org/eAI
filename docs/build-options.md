# Build Options Reference

This page lists every CMake option and cache variable that eAI's build defines
or reads, as found in the top-level `CMakeLists.txt`, the module
`CMakeLists.txt` files, `tests/CMakeLists.txt`, the toolchain files under
`cmake/`, and `CMakePresets.json`. For each option it gives the default, what
the option adds to the build (sources, compile definitions, link libraries),
and how options interact. Several options are declared but have no effect on
the build; they are listed as such rather than left out, because presets,
Conan and the Python packaging pass some of them.

## Source files

- `CMakeLists.txt` — module options, platform options, accelerator options, eIPC/llama.cpp/adaptive options, auto-detection, install rules
- `platform/CMakeLists.txt` — `EAI_HAL_THREAD`, `EAI_HAL_FS`, `EAI_HAL_NET`
- `bci/CMakeLists.txt` — `EAI_BCI_SIMULATOR`, `EAI_BCI_OPENBCI`, `EAI_BCI_EMOTIV`, `EAI_BCI_MUSE`, `EAI_BCI_TINYML`
- `common/CMakeLists.txt`, `min/CMakeLists.txt`, `accel/CMakeLists.txt`, `cli/CMakeLists.txt` — where options take effect
- `tests/CMakeLists.txt` — test targets, `NDEBUG` stripping
- `cmake/toolchain-arm-cortex-m4.cmake`, `cmake/toolchains/*.cmake` — cross toolchains
- `CMakePresets.json` — configure, build and test presets

Requirements set by the top-level file: `cmake_minimum_required(VERSION 3.16)`,
`project(EAI VERSION 0.2.0 LANGUAGES C)`, `CMAKE_C_STANDARD 11` (required).
On Apple hosts the OBJC language is enabled as well.

## Module options

Defined in `CMakeLists.txt`.

| Option | Default | Effect |
|---|---|---|
| `EAI_BUILD_MIN` | `ON` | `add_subdirectory(min)` → target `eai_min`. |
| `EAI_BUILD_FRAMEWORK` | `ON` | `add_subdirectory(framework)` → target `eai_framework`. Also gates the framework tests (`eai_test_framework`, `eai_test_ekf`, `eai_test_sensor_fusion`, and on non-`Generic` systems `eai_test_modbus`, `eai_test_mqtt`). |
| `EAI_BUILD_BCI` | `ON` | `add_subdirectory(bci)` → target `eai_bci`. Gates the four `eai_test_bci_*` tests. |
| `EAI_BUILD_CLI` | `ON` | `add_subdirectory(cli)` → executable `eai`. Forced OFF (normal variable) when `CMAKE_SYSTEM_NAME` is `Generic`; forced OFF in the cache by `cmake/toolchains/toolchain-ios.cmake`. Gates the `eai_cli_run_options_tests` CTest. |
| `EAI_BUILD_TESTS` | `OFF` | `enable_testing()` and `add_subdirectory(tests)`. |
| `EAI_BUILD_ACCEL` | `ON` | `add_subdirectory(accel)` → target `eai_accel`; installs it and `accel/include/eai`. Gates `eai_test_accel`, `eai_test_tensor`, `eai_test_accel_backend`. |
| `EAI_BUILD_FORMATS` | `ON` | `add_subdirectory(formats)` → target `eai_formats`; installs it and `formats/include/eai`. Gates `eai_test_formats`, `eai_test_convert`, `eai_test_formats_ext`. |
| `EAI_BUILD_TOOLS` | `OFF` | Read only in `cli/CMakeLists.txt`: when ON **and** `EAI_BUILD_ACCEL` **and** `EAI_BUILD_FORMATS` are ON, adds `tools/bench/eai_bench.c`, `tools/convert/eai_convert.c`, `tools/profile/eai_profile.c` to `eai`, defines `EAI_BUILD_TOOLS` (PRIVATE), and links `eai_accel`, `eai_formats` (and `m` on UNIX). This enables the `bench`, `convert` and `profiler` CLI subcommands. Silently ignored if either of the other two is OFF or if the CLI is not built. |
| `EAI_BUILD_SHARED` | `OFF` | **No effect.** Declared with the description "Build shared library (libeai.so/dll)" but not read by any CMakeLists.txt; every library is `add_library(... STATIC ...)`. Passed by `conanfile.py` (`shared` option) and by `bindings/python/pyproject.toml`. |
| `EAI_BUILD_ADAPTIVE` | `ON` | **No effect.** Not read anywhere. `common/src/adaptive.c` and `framework/src/adaptive.c` are always compiled. |

`common/` (`eai_common`), `platform/` (`eai_platform`) and `models/`
(`eai_models`) have no option and are always built.

## Platform options

Defined in `CMakeLists.txt`, except the HAL options which are defined in
`platform/CMakeLists.txt`.

| Option | Default | Effect |
|---|---|---|
| `EAI_PLATFORM_EOS` | `OFF` | Adds `platform/src/platform_eos.c` to `eai_platform` and defines `EAI_PLATFORM_EOS_ENABLED` (PUBLIC). `eai_platform_detect()` then selects `eai_platform_eos_ops` on hosts that are not Windows, Apple or Android. |
| `EAI_PLATFORM_LINUX` | `ON` | Summary output only. Set to OFF automatically on WIN32, APPLE, ANDROID and `Generic`. |
| `EAI_PLATFORM_WINDOWS` | `OFF` | Summary output only. Set to ON automatically on WIN32. |
| `EAI_PLATFORM_MACOS` | `OFF` | Summary output only. Set to ON automatically on APPLE (including iOS). |
| `EAI_PLATFORM_ANDROID` | `OFF` | Summary output only. Set to ON automatically when `ANDROID` is set. |
| `EAI_PLATFORM_CONTAINER` | `OFF` | Summary output only. `platform_container.c` is always compiled and container detection happens at run time. Passed by the `container-x64-release` preset and the `Dockerfile`. |
| `EAI_PLATFORM_IOS` | `OFF` | **No effect** (not read, not printed). |
| `EAI_PLATFORM_ZEPHYR` | `OFF` | **No effect.** `platform/src/hal/zephyr/core_zephyr.c` is not in any source list. |
| `EAI_PLATFORM_FREERTOS` | `OFF` | **No effect.** `platform/src/hal/freertos/core_freertos.c` is not in any source list. |
| `EAI_PLATFORM_BAREMETAL` | `OFF` | **No effect on sources.** Set to ON automatically for `Generic` targets, but it is not passed as a compile definition and `platform/src/hal/baremetal/core_baremetal.c` is not compiled. |
| `EAI_HAL_THREAD` | `ON` | UNIX only: adds `src/hal/posix/thread_posix.c` and links `pthread` PRIVATE (except on Android, where pthread is in libc). |
| `EAI_HAL_FS` | `ON` | UNIX only: adds `src/hal/posix/fs_posix.c`. |
| `EAI_HAL_NET` | `ON` | UNIX only: adds `src/hal/posix/net_posix.c`. |

The three `EAI_HAL_*` options have no effect on Windows (all Windows HAL files
are always added) or on `Generic` targets (no HAL files are added). The
auto-detection uses `set()` (normal variables), so passing for example
`-DEAI_PLATFORM_LINUX=ON` on Windows is overridden for that configure run.

`cmake/toolchains/toolchain-ios.cmake` sets `EAI_HAL_GPIO` to OFF in the cache;
no CMakeLists.txt reads `EAI_HAL_GPIO`, and on UNIX `gpio_linux.c` is always
compiled.

## Accelerator options

Defined in `CMakeLists.txt`, applied in `accel/CMakeLists.txt`. They only
matter when `EAI_BUILD_ACCEL=ON`. All three backends are stubs (their sources
log "initialized (stub)"), and they are not registered automatically: an
application must call `eai_accel_register()` with `eai_accel_vulkan_ops`,
`eai_accel_qnn_ops` or `eai_accel_coreml_ops`.

| Option | Default | Effect |
|---|---|---|
| `EAI_ACCEL_VULKAN` | `OFF` | Adds `accel/src/backend_vulkan.c`, defines `EAI_ACCEL_VULKAN` (PUBLIC). Links nothing extra. |
| `EAI_ACCEL_COREML` | `OFF` | Only together with `APPLE`: adds `accel/src/backend_coreml.m`, defines `EAI_ACCEL_COREML` (PUBLIC), links `-framework Foundation` and `-framework CoreML` (PRIVATE). Ignored on other hosts. |
| `EAI_ACCEL_QNN` | `OFF` | Adds `accel/src/backend_qnn.c`, defines `EAI_ACCEL_QNN` (PUBLIC). Links nothing extra. |

## Runtime and integration options

| Option | Default | Effect |
|---|---|---|
| `EAI_LLAMA_CPP` | `OFF` | Only when `EAI_BUILD_MIN=ON`: adds `min/src/runtime_llama.c` to `eai_min`, defines `EAI_LLAMA_CPP_ENABLED` (PUBLIC) and runs `find_package(llama QUIET)`. If found, links `llama` PUBLIC; if not, prints the warning `llama.cpp not found — set -Dllama_DIR=/path/to/llama.cpp/lib/cmake/llama` and continues, so the link of any executable using `eai_min` will then fail on unresolved llama symbols. With the definition set, `eai_min_runtime_create(rt, EAI_RUNTIME_LLAMA_CPP)` uses `eai_runtime_llama_ops` instead of the stub. |
| `llama_DIR` | unset | Standard `find_package` hint for the llama.cpp CMake package; used only with `EAI_LLAMA_CPP=ON`. |
| `EAI_EIPC_ENABLED` | `OFF` | Runs `add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../eipc/sdk/c ${CMAKE_BINARY_DIR}/eipc_c_sdk EXCLUDE_FROM_ALL)` — the eIPC repository must be checked out as a sibling directory named `eipc`. Adds `common/src/eipc_listener.c` to `eai_common`, defines `EAI_EIPC_ENABLED` (PUBLIC, so it reaches every dependent target) and links `eipc_c` PUBLIC. Effects of the definition: `eai serve` in the CLI becomes functional, and the body of `bci/src/bci_eipc.c` is compiled. |

## BCI options

Defined in `bci/CMakeLists.txt`; only exist when `EAI_BUILD_BCI=ON`. Each one
only adds a PUBLIC compile definition to `eai_bci`; the source files are always
in the source list and guard their bodies with the definition.

| Option | Default | Definition | Effect in code |
|---|---|---|---|
| `EAI_BCI_SIMULATOR` | `ON` | `EAI_BCI_SIMULATOR_ENABLED` | Nothing in the code tests this definition; the simulator device is always compiled and is the default device in `eai_bci_create()`. |
| `EAI_BCI_OPENBCI` | `OFF` | `EAI_BCI_OPENBCI_ENABLED` | Compiles `device_openbci.c`, declares `eai_bci_device_openbci_ops` in `eai_bci/device.h`, and makes the name `"openbci"` selectable in `eai_bci_create()`. Built and tested in CI (`ci.yml`, "Build & test OpenBCI backend"). |
| `EAI_BCI_EMOTIV` | `OFF` | `EAI_BCI_EMOTIV_ENABLED` | Compiles `device_emotiv.c` and declares its ops. The adapter is an acquisition stub and is deliberately not selectable by name in `eai_bci_create()`. |
| `EAI_BCI_MUSE` | `OFF` | `EAI_BCI_MUSE_ENABLED` | Same as Emotiv, for `device_muse.c`. |
| `EAI_BCI_TINYML` | `OFF` | `EAI_BCI_TINYML_ENABLED` | Declares `eai_bci_decoder_tinyml_ops` in `eai_bci/decoder.h`, but no source defines it; the decoder name `"tinyml"` resolves to NULL. |

## Compile-time macros (not CMake options)

These are preprocessor macros with defaults in headers or sources. Set them
with `-D` in `CMAKE_C_FLAGS` or `add_compile_definitions` if needed.

| Macro | Default | Where | Notes |
|---|---|---|---|
| `EAI_HAS_HOST_SOCKETS` | defined by `common/CMakeLists.txt` (PUBLIC) unless `CMAKE_SYSTEM_NAME` is `Generic` | `common/src/tools_builtin.c`, `min/src/router.c`, `framework/src/connector_{mqtt,opcua,modbus}.c` | Without it, socket code compiles to stubs and the `http.get` built-in tool is not registered. |
| `EAI_BCI_MAX_CHANNELS` | `8` | `bci/include/eai_bci/types.h` | Set to `4` by `cmake/toolchain-arm-cortex-m4.cmake` and `cmake/toolchains/toolchain-arm-cortex-m4.cmake` via `add_compile_definitions`. |
| `EAI_BCI_RING_SIZE` | `256` | `bci/include/eai_bci/types.h` | Set to `128` by the Cortex-M4 toolchain files. |
| `EAI_SECBOOT_REAL` | undefined | `framework/src/secure_boot.c` | When undefined or `0`, compiling `secure_boot.c` emits a `#warning` (GCC/Clang) or `#pragma message` (MSVC) saying it is the development stub. Defining it to `1` only removes the warning; it does not change the code. |
| `EAI_BUILD_DLL`, `EAI_USE_DLL` | undefined | `common/include/eai/eai_api.h` | Select `__declspec(dllexport)` / `dllimport` for `EAI_API` on Windows. Not set by any CMakeLists.txt. |

## Interactions and pitfalls

These combinations were checked by configuring and building in a scratch
directory with MinGW-w64 GCC and Ninja on Windows (see the PR notes):

- `EAI_BUILD_FRAMEWORK=OFF` with `EAI_BUILD_CLI=ON`: configures, but
  `cli/src/main.c` fails with `eai_fw/eai_framework.h: No such file or directory`.
  The CLI always includes and links both `eai_min` and `eai_framework`.
- `EAI_BUILD_MIN=OFF` with `EAI_BUILD_CLI=ON`: same failure on `eai_min/eai_min.h`.
  With `EAI_BUILD_TESTS=ON`, `eai_test_min`, `eai_test_agent` and
  `eai_test_memory` also link `eai_min` unconditionally.
- `EAI_BUILD_ACCEL=OFF` with `EAI_BUILD_FORMATS=ON` (the default): configures,
  but `eai_formats` fails with `eai/accel.h: No such file or directory`. Turn
  formats off too.
- `EAI_BUILD_TOOLS=ON` needs both `EAI_BUILD_ACCEL` and `EAI_BUILD_FORMATS`; if
  either is OFF the option is ignored without a message.
- `EAI_EIPC_ENABLED=ON` needs `../eipc/sdk/c` to exist relative to the eAI
  source directory; otherwise `add_subdirectory` fails at configure time.
- Cross builds to `Generic` systems (the Cortex-M, RISC-V toolchains) turn the
  CLI off, compile no HAL sources and drop `EAI_HAS_HOST_SOCKETS`. Framework and
  BCI are still built unless turned off.

## Toolchain files

| File | `CMAKE_SYSTEM_NAME` | Compiler | Notes |
|---|---|---|---|
| `cmake/toolchain-arm-cortex-m4.cmake` | `Generic` | `arm-none-eabi-gcc` | Same content as the `toolchains/` copy except the usage comment. |
| `cmake/toolchains/toolchain-arm-cortex-m4.cmake` | `Generic` | `arm-none-eabi-gcc` | `-mcpu=cortex-m4 -mthumb -mfloat-abi=hard -mfpu=fpv4-sp-d16`, `-Os`, gc-sections; defines `EAI_BCI_MAX_CHANNELS=4`, `EAI_BCI_RING_SIZE=128`; `CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY`. Used by CI and the `cortex-m4-release` preset. |
| `cmake/toolchains/toolchain-arm-cortex-m7.cmake` | `Generic` | `arm-none-eabi-gcc` | `-mcpu=cortex-m7 ... -mfpu=fpv5-sp-d16`, `--specs=nosys.specs`. |
| `cmake/toolchains/toolchain-arm-cortex-m33.cmake` | `Generic` | `arm-none-eabi-gcc` | `-mcpu=cortex-m33 ... -mcmse`. |
| `cmake/toolchains/toolchain-arm-cortex-m0plus.cmake` | `Generic` | `arm-none-eabi-gcc` | `-mfloat-abi=soft`, `-Os`. |
| `cmake/toolchains/toolchain-riscv32.cmake` | `Generic` | `riscv32-unknown-elf-gcc` | `-march=rv32imc -mabi=ilp32`, `-Os`. |
| `cmake/toolchains/toolchain-arm-cortex-a-linux.cmake` | `Linux` | `aarch64-linux-gnu-gcc` | Used by the `linux-arm64-release` preset. |
| `cmake/toolchains/toolchain-android-ndk.cmake` | `Android` | NDK | API level 26, `arm64-v8a`; takes the NDK path from the `ANDROID_NDK_HOME` environment variable if set. (CI uses the NDK's own `android.toolchain.cmake` instead.) |
| `cmake/toolchains/toolchain-ios.cmake` | `iOS` | Xcode | Deployment target 14.0, `arm64`; forces `EAI_BUILD_CLI=OFF` and `EAI_HAL_GPIO=OFF` in the cache. |

## CMakePresets.json

Preset file version 6, minimum CMake 3.16 declared in the file (version-6
presets themselves need CMake 3.25 or newer to be read). All binary
directories are `${sourceDir}/build/<preset-name>`.

| Configure preset | Host condition | Cache variables |
|---|---|---|
| `linux-x64-debug` | Linux | `CMAKE_BUILD_TYPE=Debug`, `EAI_BUILD_TESTS=ON`, `EAI_BUILD_ACCEL=ON`, `EAI_BUILD_FORMATS=ON` |
| `linux-x64-release` | Linux | `Release`, `EAI_BUILD_TESTS=OFF`, `EAI_BUILD_ACCEL=ON`, `EAI_BUILD_FORMATS=ON` |
| `linux-arm64-release` | Linux | `Release`, `CMAKE_TOOLCHAIN_FILE=cmake/toolchains/toolchain-arm-cortex-a-linux.cmake`, `EAI_BUILD_TESTS=OFF` |
| `windows-x64-debug` | Windows | generator `Visual Studio 17 2022`, arch `x64`, `Debug`, `EAI_BUILD_TESTS=ON`, `EAI_BUILD_ACCEL=ON`, `EAI_BUILD_FORMATS=ON` |
| `windows-x64-release` | Windows | `Visual Studio 17 2022`, `x64`, `Release`, `EAI_BUILD_TESTS=OFF` |
| `macos-x64-release` | Darwin | `Release`, `CMAKE_OSX_ARCHITECTURES=x86_64` |
| `macos-arm64-release` | Darwin | `Release`, `CMAKE_OSX_ARCHITECTURES=arm64` |
| `cortex-m4-release` | none | `Release`, Cortex-M4 toolchain, `EAI_HAL_THREAD/FS/NET=OFF`, `EAI_BUILD_CLI/BCI/FRAMEWORK/FORMATS=OFF` |
| `cortex-m7-release` | none | `Release`, Cortex-M7 toolchain, same OFF list as Cortex-M4 |
| `container-x64-release` | Linux | `Release`, `EAI_PLATFORM_CONTAINER=ON`, `EAI_BUILD_TESTS=ON` |

On the Cortex-M presets, `EAI_HAL_*=OFF` has no effect (no HAL files are
compiled for `Generic` targets anyway) and `EAI_BUILD_CLI=OFF` matches what the
top-level file forces. `EAI_PLATFORM_CONTAINER=ON` only changes the configure
summary.

Build presets exist only for `linux-x64-debug`, `linux-x64-release`,
`windows-x64-debug` (configuration `Debug`), `windows-x64-release`
(`Release`), `macos-arm64-release` and `cortex-m4-release`. Test presets exist
for `linux-x64-debug` and `windows-x64-debug` (`outputOnFailure: true`). For the
other configure presets, build with `cmake --build build/<preset>`.

```sh
cmake --preset linux-x64-debug
cmake --build --preset linux-x64-debug
ctest --preset linux-x64-debug
```

## Test build notes

`tests/CMakeLists.txt` removes `-DNDEBUG` and `/DNDEBUG` from
`CMAKE_C_FLAGS_RELEASE`, `_RELWITHDEBINFO` and `_MINSIZEREL` for the `tests/`
directory only, because every test uses `assert()`. Library targets keep
`NDEBUG`. With the default options and `EAI_BUILD_TESTS=ON`, the Windows (MinGW-w64) build checked for this page registered 31 CTest tests
(including `eai_cli_run_options_tests`, which runs `tests/test_cli_run_options.cmake`
against the built `eai`).

## Other build descriptors

- `build.yaml` is input for an external `ebuild` tool (`backend: cmake`,
  defines `EAI_BUILD_TESTS`, `EAI_BUILD_ACCEL`, `EAI_BUILD_FORMATS` ON, and a
  target matrix that names presets). CMake does not read it. See
  `docs/configuration.md`.
- `conanfile.py`, `vcpkg.json`, `Dockerfile` and `bindings/python/pyproject.toml`
  pass options to this build; see `docs/installation.md`.
