# FAQ

## What is `eAI`?

The on-device AI layer of the EmbeddedOS ecosystem: a C11 library set with a
runtime contract for loading and running models, the EAI-Min agent runtime,
the EAI-Framework orchestration platform, GGUF/ONNX parsers, a CPU tensor
backend, a BCI pipeline, platform adapters and the `eai` CLI. See [Home](Home).

## Is it ready for production?

No. The project describes itself as experimental. The default inference
runtime is a development stub (a llama.cpp backend is available with
`-DEAI_LLAMA_CPP=ON`), the Vulkan, CoreML and QNN accelerator backends are
stubs, OPC UA covers only the transport handshake, and secure boot is a
development stub. The
[README status table](https://github.com/embeddedos-org/eAI/blob/master/README.md#status)
has the details.

## Does the repository include model weights?

No. `models/` is a metadata catalog of 12 quantized LLMs; no weights are
included.

## Which branch does this wiki describe?

`master`, checked at [`f90c374`](https://github.com/embeddedos-org/eAI/commit/f90c37462fadda3049cdc0fc137168d3c4d56891).

## Where are setup instructions?

Start with [Getting Started](Getting-Started), then the [README](https://github.com/embeddedos-org/eAI/blob/master/README.md) for the full option table and platform support.

## How do I build a deployment profile?

You do not build one. Profiles are compiled into the library and selected at
run time with `eai profile <name>` or `eai run --profile <name>`. There is no
`EAI_PROFILE` CMake option.

## How do I contribute?

Follow [CONTRIBUTING](https://github.com/embeddedos-org/eAI/blob/master/CONTRIBUTING.md) and [Development](Development). Every pull request must close an issue in this repository with `Fixes #<number>` in its description.

## How do I run tests?

`cmake -B build -DEAI_BUILD_TESTS=ON`, `cmake --build build --parallel`, then
`ctest --test-dir build --output-on-failure`. Python suites run with
`python -m pytest tests/ -v`. See [Development](Development).

## How do I report a security issue?

Privately, as described on [Security](Security) and in [SECURITY](https://github.com/embeddedos-org/eAI/blob/master/SECURITY.md). Do not open a public issue.

## Is the wiki authoritative?

No. The [embeddedos-org/eAI source tree](https://github.com/embeddedos-org/eAI) is authoritative. The wiki is a repository-specific guide to that source.
