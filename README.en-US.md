<p align="center">
  <img src="projects/brostu/res/aurora_clean.png" alt="BroSTU" width="100%">
</p>

<h1 align="center">BroSTU</h1>

<p align="center">
  A cross-platform desktop workbench for browser runtime integration,
  environment management, diagnostics, and capability validation
</p>

<p align="center">
  <a href="README.md">简体中文</a> ·
  <a href="README.en-US.md">English</a>
</p>

<p align="center">
  <a href="LICENSE"><img alt="License: MIT" src="https://img.shields.io/badge/License-MIT-yellow.svg"></a>
  <img alt="C++ 20" src="https://img.shields.io/badge/C%2B%2B-20-00599C.svg">
  <img alt="CMake 3.21+" src="https://img.shields.io/badge/CMake-3.21%2B-064F8C.svg">
  <img alt="Platforms" src="https://img.shields.io/badge/Platforms-Windows%20%7C%20macOS%20%7C%20Linux-4B5563.svg">
</p>

BroSTU is the open-source desktop application from OrbitBridge Studio. It
preserves the complete original interface and workflows for managing browser
environments, invoking runtime capabilities, inspecting structured logs,
diagnosing network and proxy issues, and validating MCP and browser tooling
through manual or deterministic test flows.

> [!IMPORTANT]
> This repository contains only the BroSTU desktop client, its client-side
> dynamic-loading adapter, and the ABI declarations required to compile it.
> The private browser runtime implementation, standalone MCP server, cloud
> credentials, and distributable runtime binaries are not included. The app
> can be built and can open its initialization dialog independently, but a
> compatible runtime plus a valid `apiKey` or `userSig` is required to enter
> runtime-backed workspaces.

## Contents

- [Project Scope](#project-scope)
- [Capabilities](#capabilities)
- [Architecture and Open-Source Boundary](#architecture-and-open-source-boundary)
- [Repository Layout](#repository-layout)
- [Requirements](#requirements)
- [Quick Start](#quick-start)
- [Initialization and Local Data](#initialization-and-local-data)
- [Build Presets and Options](#build-presets-and-options)
- [Dependencies](#dependencies)
- [Development and Verification](#development-and-verification)
- [Troubleshooting](#troubleshooting)
- [Contributing](#contributing)
- [License](#license)

## Project Scope

BroSTU is not the browser runtime itself and does not implement private SDK
business logic locally. It is a desktop console for development, integration,
and support workflows. A compatible external runtime is loaded dynamically to
provide the operations exposed through the UI.

This boundary has two direct consequences:

- The open-source repository can configure, compile, package resources, and
  link the desktop application on its own.
- Runtime-backed operations become available only after initialization. With
  no external runtime, the application remains at the initialization dialog.

## Capabilities

| Area | Current functionality |
| --- | --- |
| Environment management | List, pagination, search, cache sync, create, read, update, destroy, open, and close |
| Browser operations | Launch request preview, status, page commands, environment review, batch and lifecycle actions |
| Cookie tools | Callback persistence, history, editing, health checks, and structured result views |
| Runtime diagnostics | Initialization echo, runtime information, browser information, network and system proxy diagnostics |
| Kernel management | Browser kernel status, download/install flow, cache refresh, and cache cleanup |
| Capability validation | Request templates, argument validation, async results, and event callback inspection |
| MCP workbench | Health, Initialize, Tools, Tool Call, Session, and Global/Single-Env endpoint checks |
| Deterministic MCP suites | Protocol, resources, concurrency, global administration, single-environment browser flows, and reports |
| Log analysis | Runtime events, JSON formatting, error-code mapping, detail views, filtering, and sensitive-field redaction |
| Local persistence | SQLite settings, logs, runtime events, environment cache, cookies, snapshots, and operation history |
| Localization | Simplified Chinese, Traditional Chinese (Taiwan), and English (US), switchable at runtime |
| Resource delivery | Debug prefers source resources; Release embeds XML, images, and localization data in the executable |

## Architecture and Open-Source Boundary

```mermaid
flowchart LR
    User[Developer / Integrator] --> UI[BroSTU Desktop UI]
    UI --> Store[(Local SQLite)]
    UI --> Adapter[Client Dynamic-Loading Adapter]
    Adapter --> ABI[Public ABI Declarations]
    ABI --> Runtime[Compatible External Runtime<br/>Not in this repository]
    Runtime --> Browser[Browser Environments and Kernels]
    Runtime --> API[Remote API]
    UI --> MCP[MCP Client and Validation Suites]
    MCP --> Endpoint[External MCP / Web API Endpoint]
```

`projects/brostu/include/brosdk/interface/brosdk.h`,
`projects/brostu/include/brosdk.hpp`, and
`projects/brostu/src/brosdk.cc` are BroSTU's invocation contract and
client-side adapter. They do not contain the runtime core implementation.

The MCP pages are also client and validation tools. This repository does not
build or distribute an MCP server.

## Repository Layout

```text
OrbitBridge-Studio/
├─ projects/
│  └─ brostu/                 # Application, windows, resources, client adapter
├─ 3rdparty/
│  ├─ libwxui/                # XML-driven wxWidgets UI layer
│  ├─ libstl/ libconv/        # String, path, and conversion support
│  ├─ libsys/ libcrypt/       # Cross-platform system and crypto support
│  ├─ dispatch/               # Project utility headers
│  ├─ rapidjson/              # JSON parsing and generation
│  ├─ cpp-httplib/            # Local HTTP client
│  └─ utfcpp/                 # UTF-8 conversion
├─ build/                     # CMake modules, resource generator, vcpkg triplets
├─ scripts/                   # Windows, macOS, and Linux build/run scripts
├─ CMakeLists.txt
├─ CMakePresets.json
└─ vcpkg.json
```

Build trees are written to `out/`; executables and app bundles are written to
`bin/<configuration>/`. Both paths are excluded by `.gitignore`.

## Requirements

Common requirements:

- Git
- CMake 3.21 or newer
- A C++20-capable compiler
- Python 3 for localization and embedded-resource generation
- A bootstrapped [vcpkg](https://github.com/microsoft/vcpkg) checkout
- `VCPKG_ROOT` set to the vcpkg root directory

| Platform | Toolchain | Notes |
| --- | --- | --- |
| Windows x64 | Visual Studio 18 2026/Insiders with Desktop development with C++ | Matches the checked-in `windows-*` presets |
| macOS arm64 | Xcode Command Line Tools and Ninja | Minimum deployment target: macOS 11.0 |
| macOS x64 | Xcode Command Line Tools and Ninja | Minimum deployment target: macOS 10.15 |
| Linux x64 | Clang, Ninja, and GTK development packages | Ubuntu/Debian setup script is included |

## Quick Start

### Windows

Set the vcpkg path for the current PowerShell session:

```powershell
$env:VCPKG_ROOT = 'D:\vcpkg'
```

Configure and build Debug:

```powershell
cmake --preset windows-debug
cmake --build --preset windows-debug --target brostu
```

Run the application:

```powershell
.\bin\Debug\brostu.exe
```

Build Release:

```powershell
cmake --preset windows-release
cmake --build --preset windows-release --target brostu
```

`scripts\build-vs2026.bat` is also available for the Windows Debug configure
and build flow.

### macOS

Apple Silicon:

```bash
export VCPKG_ROOT="$HOME/source/vcpkg"
cmake --preset macos-arm64-debug
cmake --build --preset macos-arm64-debug --target brostu
open ./bin/Debug/brostu.app
```

On Intel Macs, replace the preset with `macos-x64-debug`. Release builds use
`macos-arm64-release` or `macos-x64-release`.

The build script is an alternative:

```bash
chmod +x ./scripts/build-macos.sh
./scripts/build-macos.sh Debug
```

It defaults to `arm64`. For Intel:

```bash
MACOS_ARCHS=x86_64 ./scripts/build-macos.sh Debug
```

### Linux (Ubuntu / Debian)

The setup script installs system build dependencies and installs or reuses
vcpkg. It does not persist environment variables in the current shell, so
`VCPKG_ROOT` must still be exported afterward.

```bash
chmod +x ./scripts/linux-ubuntu.sh \
         ./scripts/build-linux.sh \
         ./scripts/run-brostu-linux.sh

./scripts/linux-ubuntu.sh --vcpkg-root "$HOME/source/vcpkg"
export VCPKG_ROOT="$HOME/source/vcpkg"

./scripts/build-linux.sh Debug brostu
./scripts/run-brostu-linux.sh Debug
```

If system dependencies and vcpkg are already available, use the presets
directly:

```bash
export VCPKG_ROOT="$HOME/source/vcpkg"
cmake --preset linux-debug
cmake --build --preset linux-debug --target brostu -j"$(nproc)"
./bin/Debug/brostu
```

Release build and launch:

```bash
./scripts/build-linux.sh Release brostu
./scripts/run-brostu-linux.sh Release
```

Setup script options:

| Option | Purpose |
| --- | --- |
| `--vcpkg-root PATH` | Select where vcpkg is installed or reused |
| `--skip-system-packages` | Skip `apt-get` system package installation |
| `--dry-run` | Print commands without executing them |

## Initialization and Local Data

BroSTU opens an initialization dialog first. Before the main window can open,
provide the following values:

| Field | Requirement | Purpose |
| --- | --- | --- |
| Runtime library path | Required | Local path to a compatible dynamic runtime |
| API URL | Runtime-dependent | Service endpoint used by the runtime |
| Working directory | Recommended | Root for environments, kernels, extensions, and local data |
| `extsDir` | Optional | Browser extension directory |
| `logoPath` | Optional | Custom brand image path |
| Local port | Runtime-dependent | Port used by Web API and MCP validation |
| Kernel update policy | Optional | Follow backend, disable, or enable automatic updates |
| `apiKey` / `userSig` | At least one | Initialization credentials |

The default working directory is `bro/` under the application output
directory. Settings, environment cache, logs, and runtime events are stored in
`<workDir>/data/brostu.db`.

> [!WARNING]
> The current implementation stores initialization values, including
> `apiKey` and `userSig`, in the local SQLite database without operating-system
> keychain encryption. Use development or test credentials, protect the working
> directory, and never commit `bro/`, databases, logs, runtime binaries, or
> real credentials.

## Build Presets and Options

List presets available on the current host:

```bash
cmake --list-presets
cmake --build --list-presets
```

| Configure preset | Platform | Configuration | vcpkg triplet |
| --- | --- | --- | --- |
| `windows-debug` | Windows x64 | Debug | `x64-windows-static` |
| `windows-release` | Windows x64 | Release | `x64-windows-static` |
| `macos-arm64-debug` | macOS arm64 | Debug | `arm64-osx-macos11` |
| `macos-arm64-release` | macOS arm64 | Release | `arm64-osx-macos11` |
| `macos-x64-debug` | macOS x64 | Debug | `x64-osx-macos1015` |
| `macos-x64-release` | macOS x64 | Release | `x64-osx-macos1015` |
| `linux-debug` | Linux x64 | Debug | `x64-linux` |
| `linux-release` | Linux x64 | Release | `x64-linux` |

Set the compile-time default language with `BROSTU_LANGUAGE`:

```bash
cmake --preset linux-debug -DBROSTU_LANGUAGE=en-US
```

Valid values are `zh-CN`, `zh-TW`, and `en-US`. The language menu can switch
languages at runtime without rebuilding.

## Dependencies

Direct dependencies managed by `vcpkg.json`:

- wxWidgets 3.3.1 or newer
- fmt 12.1.0 or newer
- OpenSSL
- SQLite3
- dlfcn-win32 on Windows

Source dependencies maintained in this repository:

- libwxui, libstl, libconv, libsys, libcrypt, and dispatch
- RapidJSON, cpp-httplib, and utf8cpp

Third-party components remain governed by the licenses shipped in their own
directories. The root MIT license covers this project's code and does not
replace third-party license terms.

## Development and Verification

Run at least the following before submitting a change:

```powershell
cmake --preset windows-debug
cmake --build --preset windows-debug --target brostu
cmake --build --preset windows-release --target brostu
git diff --check
```

The repository currently has no standalone automated unit-test target. A clean
build is the baseline gate; runtime behavior is checked through BroSTU's module
diagnostics, capability validation, and deterministic MCP suites. Changes to
runtime behavior should record the platform, runtime version, request inputs,
and redacted results used for verification.

Resource behavior:

- Debug prefers files from `projects/brostu/res` for fast XML and image work.
- Release uses generated embedded resources and does not require the source
  resource directory at runtime.
- Generated files live under `out/projects/brostu/gen` and must not be committed.

## Troubleshooting

### CMake cannot find the vcpkg toolchain

Confirm that `VCPKG_ROOT` is available in the same shell that runs the preset:

```bash
echo "$VCPKG_ROOT"
test -f "$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"
```

PowerShell:

```powershell
$env:VCPKG_ROOT
Test-Path "$env:VCPKG_ROOT\scripts\buildsystems\vcpkg.cmake"
```

### glibc symbol error when launching from a Snap-hosted terminal

A Snap runtime can inject its own `libpthread.so.0` through `LD_LIBRARY_PATH`,
which may be incompatible with the host `libc.so.6`. Prefer the repository
launcher, which removes Snap paths:

```bash
./scripts/run-brostu-linux.sh Debug
```

Alternatively, launch from a host terminal:

```bash
env -u LD_LIBRARY_PATH ./bin/Debug/brostu
```

### The application only shows the initialization dialog

This is expected. The main workspace requires a compatible external runtime to
initialize successfully. Verify that the runtime path exists and provide a
valid `apiKey` or `userSig`. This repository does not produce that runtime.

### Debug works but Release cannot find UI resources

Rebuild `brostu_resources` and `brostu`; do not manually copy `res/`:

```bash
cmake --build --preset linux-release --target brostu_resources brostu
```

## Contributing

Issues and focused improvements are welcome through
[GitHub Issues](https://github.com/memade/orbitbridge-studio/issues).

When submitting code:

1. Keep changes focused and do not restore private runtime or standalone MCP
   server implementation.
2. Do not commit credentials, databases, logs, runtime binaries, or `out/` and
   `bin/` artifacts.
3. Explain the need, license, and cross-platform impact of any new dependency.
4. Check Simplified Chinese, Traditional Chinese, and English layouts for UI
   changes.
5. Complete at least a Debug build for the target platform; release-related
   changes should also complete a Release build.

## License

BroSTU project code is released under the [MIT License](LICENSE). Third-party
source and binary dependencies retain their respective license and copyright
notices.
