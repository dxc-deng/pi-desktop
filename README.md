# pi Desktop

原生 Windows 桌面客户端（Win32 + Microsoft Edge WebView2），通过 `pi --mode rpc` 与本地 `pi` CLI 通信。

无 Electron、无内置 Node.js 运行时，构建产物仅包含轻量原生可执行文件（`pi-desktop.exe`）与静态前端资源（`web/`），复用你本机终端里现有的 `~/.pi/agent` 配置、模型与会话历史。

---

## 核心特性

- **原生轻量宿主**：Win32 无边框窗口（支持 Per-Monitor V2 DPI 缩放、Win11 DWM 圆角与窗口状态记忆），通过 WebView2 虚拟主机映射（`https://pi-desktop.local/`）加载本地前端与严格 CSP。
- **项目管理与会话恢复**：侧栏管理最近项目，后台扫描 `~/.pi/agent/sessions`（或 `PI_CODING_AGENT_SESSION_DIR`）并支持同项目会话热切换（`switch_session`）、从历史消息分叉（`fork`）、重命名、删除与 HTML 导出会话。
- **流式富文本与工具时间线**：
  - 流式 Markdown 渲染（`marked` + `DOMPurify` + `highlight.js`）与可折叠思考块。
  - 工具调用时间线卡片，针对 `edit` / `write` 自动渲染增量行数统计与红绿文本 Diff。
- **多模态与输入补全**：
  - 支持多选图片对话框、剪贴板粘贴与拖拽上传图片附件（单张上限 5 MB）。
  - 支持 `/` 斜杠命令补全、`@` 项目文件提及补全，以及 `!` 前缀直连本地 Shell 执行（实时流式输出并支持随时中止，结果写入会话上下文）。
- **模型与对话控制**：
  - 模型与思考强度快速切换面板（`Ctrl+T`）。
  - 流式过程中支持「插话（`steer`）」/「完成后发送（`followUp`）」队列模式，以及随时中止与上下文压缩设置。
  - 底部状态栏实时显示上下文占比环形图（点击可触发带自定义保留重点的手动压缩）、累计 Token 与缓存命中率（`CH`）。
- **内置文件树与 Git 审查**：
  - **文件树视图（`Ctrl+E`）**：支持多层目录按需展开、`ReadDirectoryChangesW` 实时目录监听、右键菜单（预览文件内容 / `@` 引用 / 打开所在文件夹 / 复制路径）与只读代码预览面板。
  - **审查视图（`Ctrl+D`）**：查看分支与改动文件列表，支持「只看本会话」、未跟踪（`??`）与部分暂存（`MM`/`AM`）双状态改动预览，以及丢弃单个文件改动。
- **外观与本地路径设置**：支持浅色 / 深色 / 跟随系统主题切换，并在设置面板支持直接浏览并指定 `pi` 可执行文件路径。
- **全局命令面板（`Ctrl+K`）**：统一模糊检索会话、斜杠命令、内置操作、最近项目与 `@` 文件。
- **扩展 UI 子协议支持**：支持来自 `pi` 扩展的 `select` / `confirm` / `input` / `editor` 模态交互、状态栏与编辑器上下扩展挂件，以及可选工具审批扩展接口。

---

## 运行环境要求

- **操作系统**：Windows 10 / Windows 11（64 位）
- **WebView2 Runtime**：Microsoft Edge WebView2 Runtime（Windows 11 通常自带；Windows 10 若未安装可从微软官网获取常青版运行时）
- **`pi` CLI**：建议 `>= 1.6.0`，可在系统 `PATH` 中、`PI_DESKTOP_PI_PATH` 环境变量指定，或在应用设置面板手动选择 `pi.exe` / `pi.cmd`
- **`git`**（可选）：需在 `PATH` 中，用于文件树 Git 状态徽标与审查页

---

## 从源码构建

项目已将 C++ 第三方依赖（`nlohmann/json` 与 `Microsoft.Web.WebView2` 静态加载库）内置于 [`third_party/`](third_party/)，无需额外安装 `vcpkg` 或手动配置第三方库路径。

### 构建依赖

- **Visual Studio 2022 / 2026**（MSVC C++17 工具链与 Windows SDK `10.0.22000+`）
- **CMake** `>= 3.21`
- **Ninja**（推荐用于命令行快速构建，也可直接使用 Visual Studio 生成器）

### 方式一：CMake + Ninja + MSVC x64（推荐）

在 **x64 Native Tools Command Prompt**（或先运行 VS 的 `vcvars64.bat`）中执行：

```powershell
# Release 构建
cmake --preset ninja-release
cmake --build --preset ninja-release

# 或 Debug 构建
cmake --preset ninja-debug
cmake --build --preset ninja-debug
```

构建完成后，输出位于 `build/ninja-release/`（或 `build/ninja-debug/`），包含 `pi-desktop.exe` 与自动复制好的 `web/`、`resources/` 目录，直接运行 `pi-desktop.exe` 即可。

### 运行单元测试

```powershell
ctest --test-dir build/ninja-release --output-on-failure
```

### 方式二：生成 Visual Studio 工程

```powershell
cmake --preset vs2026-x64
cmake --build --preset vs2026-release
```

也可以直接用 Visual Studio 打开生成的 `build/vs2026-x64/pi-desktop.sln` 进行调试。

---

## 快捷键

| 快捷键 | 功能 |
| --- | --- |
| `Enter` / `Shift+Enter` | 发送消息 / 换行 |
| `Ctrl+N` | 新建对话 |
| `Ctrl+T` | 打开模型与思考强度面板（`↑↓` 选模型，`←→` 调思考强度） |
| `Ctrl+K` | 打开全局命令面板（`Tab` 切换分组） |
| `Ctrl+E` | 切换项目文件树视图 |
| `Ctrl+D` | 切换 Git 审查视图 |
| `@` / `/` / `!` | 触发项目文件引用 / 斜杠命令补全 / 内嵌 Shell 执行 |

---

## 环境变量与本地数据路径

| 项目 | 说明 |
| --- | --- |
| `PI_DESKTOP_PI_PATH` | 手动指定 `pi` 可执行文件绝对路径（优先级高于 `PATH` 查找） |
| `PI_CODING_AGENT_SESSION_DIR` | 覆盖 `pi` 会话存储根目录（默认为 `%USERPROFILE%\.pi\agent\sessions`） |
| `PI_DESKTOP_APPROVAL` | 由宿主根据审批配置注入子进程（`writes` / `all`），配合 `resources\pi-approval-extension.js`（可选）生效 |
| 配置文件 | `%APPDATA%\pi Desktop\pi-desktop-config.json`（最近项目、审批模式、窗口位置尺寸） |
| 诊断日志 | `%APPDATA%\pi Desktop\native-log.txt`（超过 2 MB 自动轮转一次） |
| WebView2 数据 | `%LOCALAPPDATA%\pi Desktop\WebView2` |

---

## 目录结构

```text
pi-desktop/
├── assets/                 # 应用图标与 SVG 标识
├── docs/                   # 文档与变更记录
│   ├── architecture.md     # 架构与模块设计说明
│   ├── CHANGELOG.md        # 版本更新记录
│   ├── CONTRIBUTING.md     # 贡献指南
│   ├── ROADMAP.md          # 演进路线图与功能增强规划
│   ├── THIRD_PARTY_NOTICES.md # 第三方组件许可声明
├── installer/              # Windows NSIS 安装包脚本
│   └── pi-desktop.nsi
├── resources/              # 可选运行时资源（工具审批扩展等）
├── src/                    # Win32 宿主与 WebView2 桥接层（C++17）
│   ├── main.cpp            # 无边框窗口、DPI、WebView2 初始化与消息循环
│   ├── bridge.cpp/.h       # WebMessage IPC 分发、后台工作线程
│   ├── bridge_contract.h   # IPC 方法与参数校验契约（单一事实源）
│   ├── pi_session.cpp/.h   # pi --mode rpc 子进程、JSONL 分帧与 Job Object 管理
│   ├── sessions_store.cpp/.h # 会话目录扫描与本地配置读写
│   ├── file_tree.cpp/.h    # 项目文件树扫描与 Git 状态汇总
│   ├── file_watch.cpp/.h   # ReadDirectoryChangesW 原生目录变更监听
│   ├── git_util.cpp/.h     # Git status / diff / discard 安全封装
│   ├── util.cpp/.h         # UTF-8 转换、子进程捕获与路径工具
│   └── app.rc              # 图标与版本信息资源
├── tests/                  # CTest 单元测试与审批扩展测试
├── third_party/            # 内置 C++ 依赖（nlohmann/json、WebView2 SDK）
├── web/                    # WebView2 前端界面（HTML / CSS / JS 与 vendor 库）
├── CMakeLists.txt
├── CMakePresets.json
├── LICENSE
└── README.md
```

---

## 相关文档

- [架构说明](docs/architecture.md)
- [更新日志](docs/CHANGELOG.md)
- [演进路线图](docs/ROADMAP.md)
- [贡献指南](docs/CONTRIBUTING.md)
- [第三方组件许可声明](docs/THIRD_PARTY_NOTICES.md)

## 许可证

本项目基于 [MIT License](LICENSE) 开源。
