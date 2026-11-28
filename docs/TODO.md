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

- [ ] **Diff 审查页增强**
  - 在 [`src/git_util.cpp`](../src/git_util.cpp) 支持未跟踪文件（`??`）内容预览（如 `git diff --no-index` 或直接读文本预览）。
  - 在 [`web/renderer.js`](../web/renderer.js) 解决 `MM` / `AM` 双态文件只显示已暂存差异的问题，支持同时查看 Staged 与 Worktree 改动。
- [ ] **文件树懒加载与文件快捷操作**
  - 为 [`src/file_tree.cpp`](../src/file_tree.cpp) 超过 `maxDepth` 标记 `truncated` 的目录增加按需展开子目录接口，支持无限层级浏览。
  - 为文件树文件节点增加右键菜单（系统默认程序打开、打开所在文件夹、复制相对路径）或轻量只读预览面板。
- [ ] **消除 UI 线程短时同步阻塞**
  - 将 [`src/bridge.cpp`](../src/bridge.cpp) 中切项目的 `session.stop()` 等待、`PickImages()` 大图读取与 Base64 编码，以及 [`FileWatcher::start()`](../src/file_watch.cpp) 的等待逻辑改为后台线程执行后通过回调投递应答。
- [ ] **前端易用性细节打磨**
  - 在命令面板 `paletteActions()`（[`web/renderer.js`](../web/renderer.js)）补上「文件树 (`Ctrl+E`)」切换项。
  - 长会话重建 `renderRebuiltMessages()` 支持分段渲染 / 延迟语法高亮，避免百轮以上历史阻塞首帧。
  - 考虑增加深色主题切换（配合 `web/styles.css` CSS 变量与代码高亮主题切换）。

---

## P2：工程化与 `v1.0.0` 正式版发布

- [ ] **建立自动化测试与 CI**
  - 新增 `tests/` 目录并接入 `CMakeLists.txt` (`enable_testing()` / `CTest`)，固化 `bridge_contract`、`git_util`、`pi_session`、`sessions_store`、`file_tree` 的单元测试。
  - 新增 `.github/workflows/ci.yml`，在 PR 与推送 `main` 时自动执行构建与 `CTest` 测试。
- [ ] **发版打包与版本管理**
  - 考虑基于 NSIS 增加安装版构建产物（检测并引导安装 WebView2 Runtime、创建开始菜单快捷方式、保留卸载入口），与当前免安装 ZIP 并存。
  - 基于已积累的改进准备 `v0.1.0-beta.2` 或整理 [`CHANGELOG.md`](CHANGELOG.md) 准备正式版 `v1.0.0`。
