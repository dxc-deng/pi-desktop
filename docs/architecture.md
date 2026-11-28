# 架构说明

`pi Desktop` 采用 **原生 Win32 宿主 + WebView2 前端** 的两层架构，不依赖 Node.js 或 Electron 运行时。

```text
+-------------------------------------------------------------------+
|  WebView2 (https://pi-desktop.local/index.html)                   |
|  web/renderer.js  <-->  web/pi-shim.js (window.pi)                |
+---------------------------------+---------------------------------+
                                  | WebMessage JSON
                                  |  -> {id, method, params}
                                  |  <- {id, ok, data|error}
                                  |  <- {channel: "pi-session-event"}
+---------------------------------v---------------------------------+
|  Win32 Host (src/main.cpp + src/bridge.cpp + bridge_contract.h)   |
|  - UI 线程消息循环 / frameless DWM / 原生文件对话框               |
|  - LifecycleWorkerLoop (session 启停 / watch / 图片 Base64 编码)  |
|  - SessionsWorkerLoop (会话目录扫描)                              |
|  - GitWorkerLoop (git status/diff/discard, files:tree/read/list)  |
|  - FileWatcher (ReadDirectoryChangesW + 300ms 防抖)               |
+---------------------------------+---------------------------------+
                                  | stdin / stdout / stderr (JSONL)
                                  | Win32 Job Object (KILL_ON_JOB_CLOSE)
+---------------------------------v---------------------------------+
|  pi --mode rpc 子进程 (src/pi_session.cpp)                        |
+-------------------------------------------------------------------+
```

---

## 核心模块职责

### 1. 窗口宿主与安全边界（`src/main.cpp`）
- **单实例保护**：通过 `Local\pi-desktop-single-instance` 命名互斥锁防止多实例并发写入同一配置或会话；二次启动时自动激活已有窗口。
- **无边框窗口**：拦截 `WM_NCCALCSIZE`、`WM_NCHITTEST`（6px 缩放热区）与 `WM_GETMINMAXINFO`（避开任务栏），结合 DWM 圆角与 WebView2 非客户区拖拽支持。
- **导航与消息隔离**：
  - 通过 `SetVirtualHostNameToFolderMapping` 将 `web/` 映射到 `https://pi-desktop.local/`，并启用严格 CSP。
  - `WebMessageReceived` 校验消息来源前缀必须为 `https://pi-desktop.local/`。
  - `NavigationStarting` 与 `NewWindowRequested` 拦截全部外部跳转，仅 `http://` / `https://` 交由系统默认浏览器打开。

### 2. IPC 契约与异步调度（`src/bridge_contract.h`、`src/bridge.cpp`）
- **单一契约源**：`bridge_contract.h` 集中定义所有前端可调用方法与参数类型/必填约束，分发前统一调用 `ipc::Validate()` 校验。
- **跨线程队列分离**：
  - `LifecycleWorkerLoop`：后台串行处理 `session:start`、`session:stop`、`files:watch` 以及选图后的文件读取与 Base64 编码，避免 UI 线程阻塞；配合 `AppState::sessionActive` 原子状态保证并发安全。
  - `SessionsWorkerLoop`：后台批量扫描会话文件前缀，避免阻塞 UI 线程。
  - `GitWorkerLoop`：独立处理 `git:*`、`files:tree`（含 `relDir` 按需展开）、`files:read`、`files:list` 与 `app:pi-version`，确保轻量文件与 Git 查询不排在大量会话扫描之后。
  - 工作线程与读取线程一律通过 `PostMessageW`（`WM_APP_PI_EVENT`、`WM_APP_BRIDGE_REPLY`）向 UI 线程投递堆分配字符串。

### 3. `pi --mode rpc` 子进程管理（`src/pi_session.cpp`）
- 使用 `CreateProcessW` 以 `CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | CREATE_SUSPENDED` 启动 `pi --mode rpc`（通过 `FormatExecutableCommand` 兼容 `.exe` 与 `.cmd`），并在恢复主线程前将其加入带 `JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE` 的 Job Object。
- 使用三条后台线程分别处理：
  - `readerLoop`：按 LF 切分 stdout JSONL，区分 `req-N` 命令响应与异步事件（单帧上限 64 MB）。
  - `stderrLoop`：持续消费 stderr 防止管道写满阻塞，保留末尾 40 行合法 UTF-8 日志用于故障诊断。
  - `timeoutLoop`：为带超时的 `pi:command` 请求提供超时看门狗。
- 关闭会话时先关闭 stdin 等待优雅退出，随后在 join 读写线程前通过 `TerminateJobObject` 清理可能存活的工具/MCP 子进程，避免管道句柄被孙进程继承导致阻塞。

### 4. Git 与文件系统安全（`src/git_util.cpp`、`src/file_tree.cpp`、`src/file_watch.cpp`）
- **固定 Git 参数**：所有 Git 调用显式注入 `-c core.quotepath=false`、`-c color.ui=false`、`-c diff.noprefix=false`、`-c core.pager=cat` 与 `--no-pager`，避免受用户全局 `.gitconfig` 影响。
- **路径安全检查**：`ResolveSafeChildPath()` 与 `GitPathIsSafe()` 归一化路径并验证必须位于项目/仓库根内，显式拒绝 `../` 越界、`.git/` 目录及符号链接/子模块（`FILE_ATTRIBUTE_REPARSE_POINT`）。
- **目录监听**：`FileWatcher` 使用重叠 I/O 调用 `ReadDirectoryChangesW` 监听项目目录树，跳过 `.git`、`node_modules`、`build` 等构建/依赖目录变化，并在 300ms 防抖后通知前端重扫。

### 5. 前端桥接与增量渲染（`web/pi-shim.js`、`web/renderer.js`）
- `pi-shim.js` 在 `window.pi` 上暴露与原 Electron preload 同形的方法集合，通过递增 `id` 关联异步请求与响应。
- `renderer.js` 通过 `requestAnimationFrame` 节流流式 Markdown 渲染（流式中间帧跳过代码高亮，`text_end` / `finalizeLive` 时统一高亮），并在所有异步数据拉取路径（项目切换、Diff、文件树）中携带序号或 `cwd` 校验防止旧响应覆盖新状态。
