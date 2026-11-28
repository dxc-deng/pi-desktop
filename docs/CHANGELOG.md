# Changelog

## [Unreleased]

### Added
- **方案 A · `pi --mode rpc` 深度能力接入**：
  - **会话热切换（`switch_session`）**：同项目内切换历史会话直接复用当前 `pi` 进程，无需销毁重启。
  - **会话分叉回溯（`get_fork_messages` + `fork`）**：支持从标题栏菜单、命令面板或悬停用户消息气泡分叉，分支创建后自动将原消息填入输入框便于微调重发。
  - **手动上下文压缩（`compact`）**：点击上下文环形进度或通过命令面板可传入可选保留重点（`customInstructions`）主动压缩。
  - **内嵌 Shell 执行（`bash` / `abort_bash` + `!` 前缀）**：输入框以 `!` 开头自动进入 Shell 模式，实时流式接收 `bash_execution_update` 输出并支持中止，输出自动计入上下文。
- **审查页增强**：支持未跟踪（`??`）文件内容预览与部分暂存（`MM`/`AM`/`RM`）工作区/已暂存双状态差异展示，并将「Diff 审查」统一简化为「审查」。
- **文件树懒加载与预览**：支持 `relDir` 按需展开超深层目录、文件行右键菜单（预览文件内容、`@` 引用、在资源管理器中显示、复制相对/完整路径）以及只读代码预览面板。
- **外观与 `pi` 路径引导**：新增跟随系统 / 浅色 / 深色主题切换（含深色语法高亮），在设置面板与欢迎页支持手动选择与持久化 `pi` 可执行文件路径。
- **工程化与安装版**：新增 `tests/`（CTest 单元测试 + 审批扩展测试）、`.github/workflows/ci.yml` CI 工作流以及 `installer/pi-desktop.nsi` Windows 安装包构建配置。
- 内置工具审批扩展 [`resources/pi-approval-extension.js`](../resources/pi-approval-extension.js) 并恢复设置面板中的「工具审批」开关，构建与 Release 打包自动包含 `resources/`。
- 为助手消息中的 Markdown 代码块和助手回复尾栏增加一键复制按钮。
- 将项目规划整理为演进路线图 [`docs/ROADMAP.md`](ROADMAP.md)（包含已完成里程碑及后续方案 B/C/D 规划），精简并整理文档目录结构。

### Changed
- 架构后台化：将 `session:start`、`session:stop`、`files:watch` 与多图 Base64 编码迁移至独立 `LifecycleWorkerLoop` 后台线程，消除 UI 线程阻塞。
- 长会话历史渲染 `renderRebuiltMessages()` 通过 `IntersectionObserver` 对非首屏历史代码块延迟高亮。
- 在命令面板补齐「文件树 (`Ctrl+E`)」切换项。

### Fixed
- 修复快速切换项目/监听时的后台任务冗余执行与 `app:pi-version` 缓存并发覆盖问题，支持设置 `pi` 路径后对失败会话自动重连。
- 修复文件树自动刷新后深层懒加载节点丢失、滚动位置复位、视图切换未关闭右键菜单、多次改名摘要取旧名以及纯确认弹窗 `Enter` 焦点等问题。
- 为无边框宿主窗口补充 `WS_SYSMENU` 样式，完善系统关闭 / 任务栏菜单行为。
- 移除改设置与切换思考强度时的冗余成功气泡提示。

## [v0.1.0-beta.1] - 2026-11-27

首个公开测试版本（Public Beta），提供基于原生 Win32 + WebView2 的轻量 `pi` 桌面端体验。

### 主要特性
- 原生 Win32 无边框宿主窗口（Per-Monitor V2 DPI、DWM 圆角、单实例保护与窗口尺寸/位置记忆）。
- 通过 `pi --mode rpc` 启动与复用本地 `pi` CLI 会话（兼容 `pi.exe` 与 npm 全局安装的 `pi.cmd`），支持自动延续最近会话、新建/切换/重命名/删除与导出 HTML 会话。
- 流式 Markdown 渲染（`marked` + `DOMPurify` + `highlight.js`）、可折叠思考块、工具调用时间线与 `edit`/`write` 增量 Diff 卡片。
- 模型与思考强度快速切换面板（`Ctrl+T`）、全局命令面板（`Ctrl+K`）、`/` 命令补全与 `@` 文件引用补全。
- 原生文件树视图（`Ctrl+E`）与 `ReadDirectoryChangesW` 实时目录监听、Git 审查视图（`Ctrl+D`）及单文件改动丢弃。
- 支持通过多选对话框、剪贴板粘贴与拖拽添加图片附件（单张上限 5 MB）。
- 静态链接 VC++ 运行库（`/MT`）与 `WebView2LoaderStatic.lib`，绿色压缩包解压即可运行（需系统已安装 WebView2 Runtime 与 `pi` CLI）。

### 已知限制
- 工具审批（`resources/pi-approval-extension.js`）扩展尚未内置于仓库，当前测试版在设置界面中暂隐藏该开关。
