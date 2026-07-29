<p align="center">
  <img src="projects/brostu/res/aurora_clean.png" alt="BroSTU" width="100%">
</p>

<h1 align="center">BroSTU</h1>

<p align="center">
  面向浏览器运行时集成、环境管理、诊断与能力验证的跨平台桌面工作台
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

BroSTU 是 OrbitBridge Studio 的开源桌面应用。它保留了完整的原版界面与工作流，
用于管理浏览器环境、调用运行时能力、分析结构化日志、诊断网络与代理问题，并对
MCP 协议及浏览器工具链执行手动或确定性验证。

> [!IMPORTANT]
> 本仓库只包含 BroSTU 桌面客户端、客户端动态加载适配层和编译所需的 ABI 声明。
> 私有浏览器运行时实现、独立 MCP 服务端、云端凭据和可分发运行库均不在本仓库中。
> 应用可以独立编译并启动初始化窗口，但进入运行时相关工作区需要另行提供兼容的
> 运行库以及有效的 `apiKey` 或 `userSig`。

## 目录

- [项目定位](#项目定位)
- [核心能力](#核心能力)
- [架构与开源边界](#架构与开源边界)
- [仓库结构](#仓库结构)
- [环境要求](#环境要求)
- [快速开始](#快速开始)
- [初始化与本地数据](#初始化与本地数据)
- [构建预设与选项](#构建预设与选项)
- [依赖说明](#依赖说明)
- [开发与验证](#开发与验证)
- [常见问题](#常见问题)
- [参与贡献](#参与贡献)
- [许可证](#许可证)

## 项目定位

BroSTU 不是浏览器运行时本身，也不在本地实现私有 SDK 业务逻辑。它是一个面向
开发、集成和支持场景的桌面控制台，通过动态加载兼容运行库来提供可视化操作面。

该边界带来两个直接结果：

- 开源仓库可以独立完成配置、编译、资源打包和桌面程序链接。
- 依赖运行时的操作只有在初始化成功后才可用；没有外部运行库时只能进入初始化窗口。

## 核心能力

| 能力域 | 当前功能 |
| --- | --- |
| 环境管理 | 环境列表、分页、搜索、缓存同步、创建、读取、更新、销毁、打开与关闭 |
| 浏览器操作 | 启动参数预览、浏览器状态、页面命令、环境复查、批量与生命周期操作 |
| Cookie 工具 | Cookie 回调留存、历史查看、编辑、健康检查与结构化结果展示 |
| 运行时诊断 | 初始化回显、运行时信息、浏览器信息、网络检测、系统代理检测 |
| 内核管理 | 浏览器内核安装状态、下载/安装流程、缓存刷新与缓存清理 |
| 能力验证 | 模块请求模板、参数校验、异步结果和事件回调观察 |
| MCP 工作台 | Health、Initialize、Tools、Tool Call、Session、Global/Single-Env 端点验证 |
| MCP 确定性套件 | 协议、资源、并发、全局管理、单环境浏览器操作及报告输出 |
| 日志分析 | 运行时事件、JSON 格式化、错误码映射、详情视图、过滤与敏感字段脱敏 |
| 本地持久化 | SQLite 设置、日志、运行事件、环境缓存、Cookie、快照和操作记录 |
| 多语言 | 简体中文、繁体中文（台湾）和 English (US)，支持运行时切换 |
| 资源交付 | Debug 优先读取源码资源，Release 将 XML、图片和本地化资源嵌入可执行文件 |

## 架构与开源边界

```mermaid
flowchart LR
    User[开发者 / 集成人员] --> UI[BroSTU 桌面界面]
    UI --> Store[(本地 SQLite)]
    UI --> Adapter[客户端动态加载适配层]
    Adapter --> ABI[公开 ABI 声明]
    ABI --> Runtime[兼容外部运行时<br/>不在本仓库]
    Runtime --> Browser[浏览器环境与内核]
    Runtime --> API[远端 API]
    UI --> MCP[MCP 客户端与验证套件]
    MCP --> Endpoint[外部 MCP / Web API 端点]
```

仓库内的 `projects/brostu/include/brosdk/interface/brosdk.h`、
`projects/brostu/include/brosdk.hpp` 和 `projects/brostu/src/brosdk.cc` 是
BroSTU 的调用契约与客户端适配代码，不包含运行时核心实现。

MCP 页面同样是客户端和验证工具；它不会在本仓库中构建或发布 MCP 服务端。

## 仓库结构

```text
OrbitBridge-Studio/
├─ projects/
│  └─ brostu/                 # BroSTU 应用、窗口、资源和客户端适配层
├─ 3rdparty/
│  ├─ libwxui/                # XML 驱动的 wxWidgets UI 层
│  ├─ libstl/ libconv/        # 字符串、路径和转换支持
│  ├─ libsys/ libcrypt/       # 跨平台系统与密码学支持
│  ├─ dispatch/               # 项目内公共头文件
│  ├─ rapidjson/              # JSON 解析与生成
│  ├─ cpp-httplib/            # 本地 HTTP 客户端
│  └─ utfcpp/                 # UTF-8 转换
├─ build/                     # CMake 模块、资源生成器和 vcpkg triplet
├─ scripts/                   # Windows、macOS、Linux 构建与运行脚本
├─ CMakeLists.txt
├─ CMakePresets.json
└─ vcpkg.json
```

构建产物写入 `out/`，可执行文件写入 `bin/<配置>/`。两者都已被
`.gitignore` 排除。

## 环境要求

通用要求：

- Git
- CMake 3.21 或更高版本
- 支持 C++20 的编译器
- Python 3，用于生成本地化头文件和嵌入资源
- 已完成 bootstrap 的 [vcpkg](https://github.com/microsoft/vcpkg)
- 环境变量 `VCPKG_ROOT` 指向 vcpkg 根目录

| 平台 | 工具链 | 说明 |
| --- | --- | --- |
| Windows x64 | Visual Studio 18 2026/Insiders，Desktop development with C++ | 与仓库 `windows-*` preset 保持一致 |
| macOS arm64 | Xcode Command Line Tools、Ninja | 最低部署目标 macOS 11.0 |
| macOS x64 | Xcode Command Line Tools、Ninja | 最低部署目标 macOS 10.15 |
| Linux x64 | Clang、Ninja、GTK 开发包 | Ubuntu/Debian 可使用仓库初始化脚本 |

## 快速开始

### Windows

在 PowerShell 中设置当前会话的 vcpkg 路径：

```powershell
$env:VCPKG_ROOT = 'D:\vcpkg'
```

配置并构建 Debug：

```powershell
cmake --preset windows-debug
cmake --build --preset windows-debug --target brostu
```

运行：

```powershell
.\bin\Debug\brostu.exe
```

构建 Release：

```powershell
cmake --preset windows-release
cmake --build --preset windows-release --target brostu
```

也可以使用 `scripts\build-vs2026.bat` 完成 Windows Debug 配置与构建。

### macOS

Apple Silicon：

```bash
export VCPKG_ROOT="$HOME/source/vcpkg"
cmake --preset macos-arm64-debug
cmake --build --preset macos-arm64-debug --target brostu
open ./bin/Debug/brostu.app
```

Intel Mac 将 preset 替换为 `macos-x64-debug`。Release 使用对应的
`macos-arm64-release` 或 `macos-x64-release`。

也可以使用构建脚本：

```bash
chmod +x ./scripts/build-macos.sh
./scripts/build-macos.sh Debug
```

脚本默认构建 `arm64`；Intel 架构可设置：

```bash
MACOS_ARCHS=x86_64 ./scripts/build-macos.sh Debug
```

### Linux（Ubuntu / Debian）

仓库脚本会安装系统构建依赖，并安装或复用 vcpkg。脚本不会永久修改当前
shell 的环境变量，因此初始化后仍需显式导出 `VCPKG_ROOT`。

```bash
chmod +x ./scripts/linux-ubuntu.sh \
         ./scripts/build-linux.sh \
         ./scripts/run-brostu-linux.sh

./scripts/linux-ubuntu.sh --vcpkg-root "$HOME/source/vcpkg"
export VCPKG_ROOT="$HOME/source/vcpkg"

./scripts/build-linux.sh Debug brostu
./scripts/run-brostu-linux.sh Debug
```

如果已经准备好系统依赖和 vcpkg，可以直接使用 preset：

```bash
export VCPKG_ROOT="$HOME/source/vcpkg"
cmake --preset linux-debug
cmake --build --preset linux-debug --target brostu -j"$(nproc)"
./bin/Debug/brostu
```

Release 构建与运行：

```bash
./scripts/build-linux.sh Release brostu
./scripts/run-brostu-linux.sh Release
```

初始化脚本支持以下参数：

| 参数 | 作用 |
| --- | --- |
| `--vcpkg-root PATH` | 指定 vcpkg 安装或复用目录 |
| `--skip-system-packages` | 跳过 `apt-get` 系统依赖安装 |
| `--dry-run` | 只打印将执行的命令 |

## 初始化与本地数据

BroSTU 启动后首先显示初始化窗口。进入主界面前，需要提供：

| 字段 | 必需性 | 说明 |
| --- | --- | --- |
| 运行库路径 | 必需 | 兼容动态运行库的本地路径 |
| API 地址 | 按运行时要求 | 运行时连接的服务地址 |
| 工作目录 | 建议设置 | 浏览器环境、内核、扩展和本地数据的根目录 |
| `extsDir` | 可选 | 浏览器扩展目录 |
| `logoPath` | 可选 | 自定义品牌图片路径 |
| 本地端口 | 按运行时要求 | Web API 和 MCP 验证所使用的端口 |
| 内核更新策略 | 可选 | 跟随后端、禁止或允许自动更新 |
| `apiKey` / `userSig` | 至少一个 | 初始化身份凭据 |

默认工作目录位于应用输出目录下的 `bro/`。设置、环境缓存、日志和运行事件
保存在 `<workDir>/data/brostu.db`。

> [!WARNING]
> 当前实现会把初始化配置（包括 `apiKey` 和 `userSig`）写入本地 SQLite
> 数据库，未提供操作系统密钥链加密。请只使用开发/测试凭据，保护工作目录，
> 不要提交 `bro/`、数据库、日志、运行库或任何真实凭据。

## 构建预设与选项

查看本机可用 preset：

```bash
cmake --list-presets
cmake --build --list-presets
```

| Configure preset | 平台 | 配置 | vcpkg triplet |
| --- | --- | --- | --- |
| `windows-debug` | Windows x64 | Debug | `x64-windows-static` |
| `windows-release` | Windows x64 | Release | `x64-windows-static` |
| `macos-arm64-debug` | macOS arm64 | Debug | `arm64-osx-macos11` |
| `macos-arm64-release` | macOS arm64 | Release | `arm64-osx-macos11` |
| `macos-x64-debug` | macOS x64 | Debug | `x64-osx-macos1015` |
| `macos-x64-release` | macOS x64 | Release | `x64-osx-macos1015` |
| `linux-debug` | Linux x64 | Debug | `x64-linux` |
| `linux-release` | Linux x64 | Release | `x64-linux` |

使用 `BROSTU_LANGUAGE` 指定编译时默认语言：

```bash
cmake --preset linux-debug -DBROSTU_LANGUAGE=en-US
```

可选值为 `zh-CN`、`zh-TW` 和 `en-US`。主界面的语言菜单可以在运行时切换，
无需重新编译。

## 依赖说明

由 `vcpkg.json` 管理的直接依赖：

- wxWidgets 3.3.1 或更高版本
- fmt 12.1.0 或更高版本
- OpenSSL
- SQLite3
- dlfcn-win32（仅 Windows）

随仓库维护的源码依赖：

- libwxui、libstl、libconv、libsys、libcrypt、dispatch
- RapidJSON、cpp-httplib、utf8cpp

各第三方组件遵循其目录中附带的许可证。根目录的 MIT 许可证只覆盖本项目自身
代码，不替代第三方组件的授权条款。

## 开发与验证

推荐在提交前至少执行：

```powershell
cmake --preset windows-debug
cmake --build --preset windows-debug --target brostu
cmake --build --preset windows-release --target brostu
git diff --check
```

当前仓库没有独立的自动化单元测试目标。编译是基础门禁；运行时行为通过 BroSTU
内置的模块诊断、能力验证和 MCP 确定性套件进行检查。涉及运行时行为的改动应记录
所用平台、运行库版本、请求参数以及脱敏后的结果。

资源策略：

- Debug 优先从 `projects/brostu/res` 读取资源，便于修改 XML 和图片后快速调试。
- Release 使用生成的嵌入资源，不依赖源码目录中的外部资源文件。
- 生成文件位于 `out/projects/brostu/gen`，不要提交到仓库。

## 常见问题

### CMake 找不到 vcpkg toolchain

确认 `VCPKG_ROOT` 在执行 `cmake --preset ...` 的同一个 shell 中有效：

```bash
echo "$VCPKG_ROOT"
test -f "$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"
```

PowerShell：

```powershell
$env:VCPKG_ROOT
Test-Path "$env:VCPKG_ROOT\scripts\buildsystems\vcpkg.cmake"
```

### Linux 从 Snap 应用终端启动时报 glibc 符号错误

Snap 运行时可能把自己的 `libpthread.so.0` 注入 `LD_LIBRARY_PATH`，与宿主系统
`libc.so.6` 不兼容。优先使用仓库启动脚本，它会过滤 Snap 路径：

```bash
./scripts/run-brostu-linux.sh Debug
```

也可以从宿主终端运行：

```bash
env -u LD_LIBRARY_PATH ./bin/Debug/brostu
```

### 程序只显示初始化窗口

这是预期行为。主工作区依赖兼容外部运行时完成初始化。确认运行库路径存在，并提供
有效的 `apiKey` 或 `userSig`。本仓库不会生成该运行库。

### Debug 能运行但 Release 找不到界面资源

重新构建 `brostu_resources` 和 `brostu`，不要手工复制 `res/`：

```bash
cmake --build --preset linux-release --target brostu_resources brostu
```

## 参与贡献

欢迎通过 [Issues](https://github.com/memade/orbitbridge-studio/issues) 报告问题或提交改进。

提交代码时请遵循以下原则：

1. 保持改动集中，不顺带恢复私有运行时或独立 MCP 服务端代码。
2. 不提交凭据、数据库、日志、运行库以及 `out/`、`bin/` 产物。
3. 新增依赖前说明必要性、许可证和跨平台影响。
4. UI 改动应同时检查简体中文、繁体中文和英文显示。
5. 至少完成目标平台的 Debug 构建；发布相关改动还应完成 Release 构建。

## 许可证

BroSTU 项目代码采用 [MIT License](LICENSE)。第三方源码和二进制依赖保留各自的
许可证与版权声明。
