# pi Desktop 演进路线图（Roadmap）

`pi Desktop` 的定位是 **Win32 + WebView2 原生轻宿主 + 零打包纯静态前端 + `pi --mode rpc` 桌面工作台**。本文档记录已完成里程碑与后续功能增强方案。

---

## 已完成里程碑

### P0：核心闭环与原生行为（已完成）

- [x] **内置工具审批扩展与开关恢复**
  - 新增 [`resources/pi-approval-extension.js`](../resources/pi-approval-extension.js)，基于 `PI_DESKTOP_APPROVAL`（`writes` / `all`）通过 `ctx.ui.confirm` 触发审批弹窗；同步纳入 [`CMakeLists.txt`](../CMakeLists.txt) 与 [`.github/workflows/release.yml`](../.github/workflows/release.yml) 打包流程，并在 [`web/index.html`](../web/index.html) 恢复 `#set-approval-mode` 设置开关。
- [x] **完善 Win32 原生窗口行为**
  - 在 [`src/main.cpp`](../src/main.cpp) 的 `CreateWindowExW` 样式中补充 `WS_SYSMENU`，完善任务栏菜单、系统关闭与 `Alt+F4` 一致性。
- [x] **代码块与消息一键复制**
  - 在 [`web/renderer.js`](../web/renderer.js) 的 `renderMarkdownInto()` 中为代码块注入复制按钮，在 `renderAssistantFinal()` 尾栏增加整条回复复制按钮。
- [x] **实测 `pi.cmd` 兼容路径**
  - 通过 `.cmd` 包装脚本实测验证 `GetPiVersion` 与 `PiSession`（`--mode rpc` 收发及子进程树关闭）。

### P1：工作台交互与性能增强（已完成）

- [x] **术语统一与「审查」页增强**
  - 全仓将「Diff 审查」统一简化为「审查」；[`src/git_util.cpp`](../src/git_util.cpp) 支持未跟踪文件（`??`）按全新增行预览（512 KB 上限 + 二进制识别）；[`web/renderer.js`](../web/renderer.js) 支持 `MM` / `AM` / `RM` 双态文件同时展示「工作区改动」与「已暂存改动」。
- [x] **文件树懒加载、右键菜单与只读预览**
  - [`src/file_tree.cpp`](../src/file_tree.cpp) 新增 `relDir` 按需展开超深层子目录，并向上汇总深层 Git 状态徽标；[`src/bridge.cpp`](../src/bridge.cpp) 新增 `files:read` 与 `app:open-file-dir`；前端增加右键菜单（预览、`@` 引用、打开所在文件夹、复制相对/完整路径）与右侧只读代码预览面板 `#tv-preview`。
- [x] **消除 UI 线程阻塞**
  - 在 [`src/bridge.cpp`](../src/bridge.cpp) 新增 `LifecycleWorkerLoop` 后台线程并将 `AppState::sessionActive` 改为 `std::atomic<bool>`，将 `session:start`、`session:stop`、`files:watch` 与多图 Base64 编码移出 UI 线程，同时为 [`RecentsStore`](../src/sessions_store.h) 增加互斥锁。
- [x] **前端细节打磨**
  - 命令面板补齐「文件树 (`Ctrl+E`)」；长会话重建 `renderRebuiltMessages()` 通过 `IntersectionObserver` 对早期历史代码块延迟高亮；新增「系统 / 浅色 / 深色」主题切换与深色语法高亮。

### P2：工程化测试、CI 与安装版（已完成）

- [x] **自动化测试与 CI**
  - 新增 [`tests/test_core.cpp`](../tests/test_core.cpp) 与 [`tests/test_approval_ext.mjs`](../tests/test_approval_ext.mjs) 并接入 [`CMakeLists.txt`](../CMakeLists.txt)（`CTest`）；新增 [`.github/workflows/ci.yml`](../.github/workflows/ci.yml)。
- [x] **安装包、引导与持久化配置**
  - 新增无需管理员权限的 [`installer/pi-desktop.nsi`](../installer/pi-desktop.nsi) 并接入 [`.github/workflows/release.yml`](../.github/workflows/release.yml)（与免安装 ZIP 并存）；新增 `dialog:pick-pi`、`config:get-pi-path`、`config:set-pi-path` 与未检测到 `pi` 时的引导配置及自动重连。

### V1.1 · 方案 A：`pi --mode rpc` 原生能力深度集成（已完成）

- [x] **同项目会话热切换（`switch_session`）**
  - 同项目已连接且空闲状态下切会话直接复用当前 `pi` 进程，避免销毁重拉。
- [x] **会话分叉回溯（`get_fork_messages` + `fork`）**
  - 在标题栏会话菜单、命令面板以及悬停用户消息气泡时提供分叉入口，切换新分支后自动将原消息填入输入框便于微调重发。
- [x] **手动上下文压缩（`compact`）**
  - 点击状态栏上下文环形进度 `#ctx-ring` 或从命令面板触发，可选填 `customInstructions` 保留重点或留空直接回车压缩。
- [x] **内嵌 Shell 命令执行（`bash` / `abort_bash` + `!` 前缀）**
  - 输入框以 `!` 开头自动切换 Shell 模式提示，实时流式消费 `bash_execution_update` 输出并支持中止，输出自动计入上下文。

---

## 后续功能增强规划（参考 GitHub 同类项目）

参考同协议上游 [badlogic/pi-mono](https://github.com/badlogic/pi-mono) / [oh-my-pi](https://github.com/can1357/oh-my-pi) 与 GitHub 上 AI Coding 桌面客户端实践（如 [winfunc/opcode](https://github.com/winfunc/opcode)、[21st-dev/1code](https://github.com/21st-dev/1code)、[prometeucorp/prometeu](https://github.com/prometeucorp/prometeu)、[anomalyco/opencode](https://github.com/anomalyco/opencode)），后续按三大方向演进：

### 方案 B：「审查」与文件树闭环升级（高优先推荐）

目标：让“看改动 → 挑问题让 `pi` 修 → 暂存并提交”全链路留在应用内完成，不破坏 `#chat > *` 与零打包器约束。

- [ ] **B1 · Git 暂存 / 取消暂存 / Commit 闭环**
  - 在 [`src/git_util.cpp`](../src/git_util.cpp) 沿用 `ResolveSafeChildPath()` 与 `--literal-pathspecs` 增加 `GitStage()`、`GitUnstage()`、`GitCommit()`，并在 [`src/bridge_contract.h`](../src/bridge_contract.h) 暴露 `git:stage`、`git:unstage`、`git:commit`。
  - 审查页左侧列表支持区分已暂存/未暂存改动与文件级一键 `+`/`-` 暂存切换；顶部提供轻量 Commit 输入区，支持结合当前暂存 diff 让 `pi` 生成提交说明草案。
- [ ] **B2 · 代码行选引用（`#L12-L30`）与 Diff 行内批注回传**
  - 文件树只读预览 `#tv-preview` 支持按行渲染与行号区间点选/`Shift+点击`，点 `@ 引用` 直接生成 `@path#L12-L30` 引用。
  - 审查页 diff 每一行悬停显示 `+` 批注入口，支持在多个位置攒下审查短评后一键汇总打包，以精确路径与行号指令发回当前会话修改。
- [ ] **B3 · 宽屏并排对照抽屉（聊天 + 预览 / 审查同屏）**
  - 在保留现有 `Ctrl+D` / `Ctrl+E` 全屏互斥视图的同时，支持宽屏下将文件树或审查抽屉停靠在主区右侧分栏对照。

### 方案 C：长对话导航、搜索与洞察

目标：提升百轮以上长会话的回看、检索与可观测性。

- [ ] **C1 · 右侧对话目录 / 锚点导航条**
  - 针对 `#chat .msg-user` 与 `.msg-bash` 在聊天区右侧边缘生成轻量提问目录刻度，悬停显示每轮摘要，点击快速平滑跳转定位。
- [ ] **C2 · `Ctrl+F` 页内高亮定位与 `Ctrl+K` 历史会话全文检索**
  - 前端为聊天区与代码预览面板增加轻量 `Ctrl+F` 搜索高亮定位条。
  - 后端 `SessionsWorkerLoop` 增加可选内容匹配扫描，支持在 `Ctrl+K` 中按报错信息、文件名或代码片段检索历史会话。
- [ ] **C3 · 会话详情与扩展状态浮窗**
  - 将 `get_session_stats` 统计（输入/输出/缓存读写 Token、缓存命中率、累计费用）及当前生效的扩展/命令汇总至状态栏可点击详情面板。

### 方案 D：多窗口与 Git Worktree 并行（中远期）

目标：支持多项目同时打开，以及单仓库下多任务并行改造不互相覆盖文件。

- [ ] **D1 · 多窗口支持（替代硬互斥单实例）**
  - 放开 [`src/main.cpp`](../src/main.cpp) 中 `Local\pi-desktop-single-instance` 的单进程限制，支持 `--cwd <path>` 参数与从界面「在新窗口打开项目」。
  - 在 [`src/sessions_store.cpp`](../src/sessions_store.cpp) 为 `pi-desktop-config.json` 的读写加上跨进程命名互斥锁（如 `Local\pi-desktop-config-lock`），防止多窗口写覆盖。
- [ ] **D2 · Git Worktree 隔离任务区**
  - 支持基于当前仓库创建隔离 Worktree（如 `.pi-worktrees/<task>`）并在新窗口中启动独立 `PiSession`，任务结束后可在主仓统一审查差异并合并或清理 Worktree。
