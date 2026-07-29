# OpenBroSDK

> 开源版原生指纹浏览器 SDK —— 多版本内核管理 · 环境隔离 · AI 自动化就绪

## 简介

OpenBroSDK 是一个开源的原生指纹浏览器开发工具包，提供多版本 Chrome/Firefox 内核管理、代理 IP 集成、Cookie 管理、会话持久化、CDP 自动化等核心能力。无论是构建多账号运营系统、自动化测试框架，还是为 AI Agent 提供浏览器操控能力，OpenBroSDK 都能帮助你快速搭建稳定、可靠的浏览器自动化基础设施。

## 核心功能

- **多版本浏览器内核管理** — 支持多版本 Chrome / Firefox 内核的按需创建与切换，每个环境独立运行、互不干扰
- **浏览器指纹管理** — 精细化控制浏览器指纹参数，支持隐身模式下的指纹自定义与伪装
- **代理 IP 集成** — 灵活配置代理，适配多种代理协议与场景
- **Cookie 与会话持久化** — Cookie 自动管理，会话状态持久化存储，重启后无缝恢复
- **CDP 自动化** — 基于 Chrome DevTools Protocol 的底层浏览器控制能力，支持点击、输入、截图、PDF 生成等高层操作
- **MCP 协议支持** — 将浏览器能力封装为 MCP (Model Context Protocol) 工具，让 AI Agent（Claude、CodeBuddy 等）直接操控指纹浏览器环境
- **多语言绑定** — 提供 Rust、Python、Go、TypeScript 等多语言 SDK 绑定与集成支持

## 快速开始

### 环境要求

- Windows x64（运行环境；编译可在任意平台进行）
- 从 [GitHub Releases](https://github.com/browsersdk/brosdk/releases) 下载原生库并放置到 `libs/` 目录：

```
libs/
├── windows-x64/
│   └── brosdk.dll
└── macos-arm64/
    └── brosdk.dylib
```

### Rust 使用示例

```rust
use brosdk::{load, init, browser_open, browser_close, shutdown};

// 加载原生库并注册回调
load(app_handle, "libs/windows-x64/brosdk.dll")?;

// 用 userSig 初始化 SDK
init("your_user_sig", "/path/to/work_dir", 8080)?;

// 打开浏览器环境 — 结果通过 "brosdk-event" 事件返回
browser_open("env-001")?;

// 关闭浏览器环境
browser_close("env-001")?;

shutdown()?;
```

### Python 使用示例

```python
# 安装
pip install brosdk-sdk

# 使用
from brosdk import BrowserSDK

sdk = BrowserSDK(api_key="your-api-key")
env = sdk.create_environment(
    kernel_version="chrome-120",
    proxy="http://proxy.example.com:8080"
)
sdk.start_environment(env.id)
```

### Go / MCP Server 使用示例

```go
// 作为 MCP Server 运行，暴露 40+ 工具给 AI Agent
// 配置文件 config.json
{
    "apiKey": "your-customer-id",
    "workDir": "D:/brosdk-data",
    "port": 5811,
    "sdkApiUrl": "https://api.brosdk.com"
}
```

## 架构概览

```
┌─────────────────────────────────────────────────────┐
│              AI Agent / MCP Client                  │
│         (Claude, CodeBuddy, 自定义应用)             │
└─────────────────────┬───────────────────────────────┘
                      │ SSE / JSON-RPC
┌─────────────────────▼───────────────────────────────┐
│              MCP SSE Server                         │
│         (40+ MCP Tools 暴露全部能力)                 │
└─────────────────────┬───────────────────────────────┘
                      │
┌─────────────────────▼───────────────────────────────┐
│            Browser Actions Layer                    │
│     点击 · 输入 · 截图 · PDF · 20+ 高层操作         │
└─────────────────────┬───────────────────────────────┘
                      │ CDP (WebSocket)
┌─────────────────────▼───────────────────────────────┐
│              Native SDK Layer                       │
│    多版本内核管理 · 指纹控制 · 代理 · 会话持久化     │
└─────────────────────────────────────────────────────┘
```

## 典型场景

| 场景 | 说明 |
|------|------|
| **多账号运营** | 每个账号使用独立的浏览器环境与指纹，避免关联封禁 |
| **自动化测试** | 多版本浏览器兼容性测试，支持 CI/CD 流水线集成 |
| **数据采集** | 配置代理 IP 池，模拟真实用户行为，降低被识别风险 |
| **AI 浏览器操控** | 通过 MCP 协议让 AI Agent 自主完成网页操作 |
| **桌面应用集成** | 基于 Tauri / Electron 构建带浏览器的桌面应用 |

## 相关项目

- [brosdk-mcp-go](https://github.com/browsersdk/brosdk-mcp-go) — BroSDK 的 MCP Server Go 实现
- [brosdk-sdk](https://github.com/browsersdk/brosdk-sdk) — Rust 绑定与 Tauri 集成
- [brosdk-playwright](https://pypi.org/project/brosdk-playwright) — Playwright 无缝集成
- [brosdk-python](https://pypi.org/project/brosdk-sdk) — Python 绑定

## 贡献指南

欢迎提交 Issue、Pull Request 或参与讨论。在贡献之前，请确保：

1. Fork 本仓库并在本地开发
2. 运行测试确保现有功能不受影响
3. 提交 PR 时附上清晰的变更说明

## 许可证

本项目采用 [MIT License](LICENSE) 开源协议。

---

**Star ⭐ 我们，让更多人发现 OpenBroSDK！**
