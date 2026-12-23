# Getting Started

## Requirements

- CMake 3.16 or newer
- A C11 compiler (GCC, Clang or MSVC)
- No external libraries for the default build. Optional features need extra
  inputs: llama.cpp for `-DEAI_LLAMA_CPP=ON`, and the eIPC C SDK checked out
  at `../eipc/sdk/c` (beside this repository) for `-DEAI_EIPC_ENABLED=ON`.
- Python 3 with `pytest` and `numpy` only if you want to run the Python suites.

## Clone and build

```bash
git clone https://github.com/embeddedos-org/eAI.git
cd eAI
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
./build/cli/eai status
```

With a multi-config generator (Visual Studio) the binary is under
`build/cli/<Config>/eai.exe`.

Or use a preset from `CMakePresets.json`:

```bash
cmake --preset linux-x64-release
cmake --build --preset linux-x64-release
```

## Run the tests

```bash
cmake -B build -DEAI_BUILD_TESTS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

With default options this registers 31 CTest suites; the count changes with
the enabled modules and the host. The Python suites run with
`python -m pytest tests/ -v`.

## Try the CLI

```bash
./build/cli/eai help                      # list commands and profiles
./build/cli/eai profile smart-camera      # show a built-in deployment profile
./build/cli/eai run --profile industrial-gateway
```

Profiles (`smart-camera`, `industrial-gateway`, `robot-controller`,
`mobile-edge`, `adaptive-edge`, `bci-assistive`) are built into the library
and chosen at run time; there is no build-time profile option. `serve` needs
`-DEAI_EIPC_ENABLED=ON`, and `bench`, `convert` and `profiler` need
`-DEAI_BUILD_TOOLS=ON`.

Without `-DEAI_LLAMA_CPP=ON` model inference uses a development stub that
returns placeholder output for anything other than small dense test models.

## Other project inputs

- `Dockerfile` and `docker-compose.yml`: containerized build and test images
  (the Dockerfile's `test-runner` target builds with `EAI_BUILD_TESTS=ON`).
- `ci/`: helper build/test scripts per host and for cross builds.
- `cmake/toolchains/`: cross-compilation toolchain files (Cortex-M0+/M4/M7/M33,
  RISC-V 32, Cortex-A Linux, Android NDK, iOS).

## Next steps

Review [Development](Development) before changing code, and [Security](Security) before reporting a vulnerability. The [README](https://github.com/embeddedos-org/eAI/blob/master/README.md) has the full option table and platform support matrix.
