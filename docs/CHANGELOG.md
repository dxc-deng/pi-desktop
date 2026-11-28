# Changelog

## [Unreleased]

### Added
- 内置工具审批扩展 [`resources/pi-approval-extension.js`](../resources/pi-approval-extension.js) 并恢复设置面板中的「工具审批」开关，构建与 Release 打包自动包含 `resources/`。
- 为助手消息中的 Markdown 代码块和助手回复尾栏增加一键复制按钮。
- 将待办清单保存至 [`docs/TODO.md`](TODO.md)，精简并整理文档目录结构。

### Fixed
- 为无边框宿主窗口补充 `WS_SYSMENU` 样式，完善系统关闭 / 任务栏菜单行为。
- 移除改设置与切换思考强度时的冗余成功气泡提示。

## [v0.1.0-beta.1] - 2026-11-27

首个公开测试版本（Public Beta），提供基于原生 Win32 + WebView2 的轻量 `pi` 桌面端体验。

### 主要特性
- 原生 Win32 无边框宿主窗口（Per-Monitor V2 DPI、DWM 圆角、单实例保护与窗口尺寸/位置记忆）。
- 通过 `pi --mode rpc` 启动与复用本地 `pi` CLI 会话（兼容 `pi.exe` 与 npm 全局安装的 `pi.cmd`），支持自动延续最近会话、新建/切换/重命名/删除与导出 HTML 会话。
- 流式 Markdown 渲染（`marked` + `DOMPurify` + `highlight.js`）、可折叠思考块、工具调用时间线与 `edit`/`write` 增量 Diff 卡片。
- 模型与思考强度快速切换面板（`Ctrl+T`）、全局命令面板（`Ctrl+K`）、`/` 命令补全与 `@` 文件引用补全。
- 原生文件树视图（`Ctrl+E`）与 `ReadDirectoryChangesW` 实时目录监听、Git Diff 审查视图（`Ctrl+D`）及单文件改动丢弃。
- 支持通过多选对话框、剪贴板粘贴与拖拽添加图片附件（单张上限 5 MB）。
- 静态链接 VC++ 运行库（`/MT`）与 `WebView2LoaderStatic.lib`，绿色压缩包解压即可运行（需系统已安装 WebView2 Runtime 与 `pi` CLI）。

### 已知限制
- 工具审批（`resources/pi-approval-extension.js`）扩展尚未内置于仓库，当前测试版在设置界面中暂隐藏该开关。
