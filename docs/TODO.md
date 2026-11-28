# pi Desktop 待办清单

从 `v0.1.0-beta.1` 迈向 `v1.0.0` 正式版的后续演进规划，按优先级排列。

---

## P0：近期高优先（补齐核心闭环与原生体验）

- [x] **补齐工具审批扩展并恢复设置开关**
  - 新增 [`resources/pi-approval-extension.js`](../resources/pi-approval-extension.js)，基于 `PI_DESKTOP_APPROVAL`（`writes` / `all`）拦截写操作或全部工具，通过 `ctx.ui.confirm` 触发前端审批弹窗。
  - 在 [`CMakeLists.txt`](../CMakeLists.txt) 与 [`.github/workflows/release.yml`](../.github/workflows/release.yml) 中增加 `resources/` 目录打包复制。
  - 恢复 [`web/index.html`](../web/index.html) 设置面板中的 `#set-approval-mode` 工具审批开关。
- [x] **完善 Win32 原生窗口行为**
  - 在 [`src/main.cpp`](../src/main.cpp) 的 `CreateWindowExW` 样式中补充 `WS_SYSMENU`，恢复任务栏右键菜单、系统关闭与 `Alt+F4` 一致性。
- [x] **代码块与消息一键复制**
  - 在 [`web/renderer.js`](../web/renderer.js) 的 `renderMarkdownInto()` 中为代码块注入复制按钮，并在 `renderAssistantFinal()` 尾栏增加整条助手回复的复制入口。
- [x] **实测 `pi.cmd` 兼容路径**
  - 实测通过 `.cmd` 包装脚本验证 `GetPiVersion` 与 `PiSession`（`--mode rpc` 命令收发及子进程树关闭）。

---

## P1：功能与交互增强（提升工作台体验）

- [x] **术语统一与审查页增强**
  - 界面、命令面板与文档统一将「Diff 审查」简化为「审查」。
  - 在 [`src/git_util.cpp`](../src/git_util.cpp) 支持未跟踪文件（`??`）按全新增行生成内容预览（512 KB 上限与二进制识别）。
  - 在 [`web/renderer.js`](../web/renderer.js) 解决 `MM` / `AM` / `RM` 双态文件只显示单侧差异的问题，同时展示「工作区改动」与「已暂存改动」。
- [x] **文件树懒加载与文件快捷操作**
  - 为 [`src/file_tree.cpp`](../src/file_tree.cpp) 增加 `relDir` 按需展开参数，点击被截断（`truncated`）目录可动态加载子目录。
  - 为文件树行增加右键菜单（预览文件内容、`@` 引用到输入框、打开所在文件夹、复制相对路径 / 完整路径），并配合 [`src/bridge.cpp`](../src/bridge.cpp) `files:read` 与 `#tv-preview` 提供轻量只读代码预览。
- [x] **消除 UI 线程短时同步阻塞**
  - 在 [`src/bridge.cpp`](../src/bridge.cpp) 新增 `LifecycleWorkerLoop` 后台线程，并将 `AppState::sessionActive` 改为 `std::atomic<bool>`；将 `session:start`、`session:stop`、`files:watch` 与 `dialog:pick-images` 选图后的文件读取/Base64 编码移出 UI 线程，同时为 [`RecentsStore`](../src/sessions_store.h) 增加互斥锁保护。
- [x] **前端易用性细节打磨**
  - 在命令面板 `paletteActions()`（[`web/renderer.js`](../web/renderer.js)）补上「文件树 (`Ctrl+E`)」切换项。
  - 长会话重建 `renderRebuiltMessages()` 通过 `IntersectionObserver` 延迟高亮非首屏的历史代码块，避免百轮历史一次性阻塞主线程。
  - 增加「跟随系统 / 浅色 / 深色」主题切换与深色代码高亮配色。

---

## P2：工程化与 `v1.0.0` 正式版发布

- [x] **建立自动化测试与 CI**
  - 新增 [`tests/test_core.cpp`](../tests/test_core.cpp) 与 [`tests/test_approval_ext.mjs`](../tests/test_approval_ext.mjs) 并接入 [`CMakeLists.txt`](../CMakeLists.txt)（`enable_testing()` / `CTest`），覆盖 `bridge_contract`、`util`、`sessions_store`、`file_tree`、`git_util`、`pi_session` 与审批扩展。
  - 新增 [`.github/workflows/ci.yml`](../.github/workflows/ci.yml)，在 PR 与推送 `main` 时自动执行前端语法校验、Release 构建与 `CTest` 测试。
- [x] **安装包、新手引导与发版配置**
  - 新增 [`installer/pi-desktop.nsi`](../installer/pi-desktop.nsi) 并接入 [`.github/workflows/release.yml`](../.github/workflows/release.yml)，提供免管理员权限安装版（检测 WebView2 Runtime、创建开始菜单与卸载入口），与免安装 ZIP 并存。
  - 新增 `dialog:pick-pi`、`config:get-pi-path`、`config:set-pi-path` 持久化配置与未找到 `pi` 时的引导选择入口，同时更新 [`CHANGELOG.md`](CHANGELOG.md)（待确认版本号后打标签发版）。
