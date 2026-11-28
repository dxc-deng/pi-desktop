# 贡献指南

欢迎为 `pi Desktop` 提交 Issue 或 Pull Request。

## 开发环境准备

1. **操作系统**：Windows 10 / 11（64 位）
2. **工具链**：
   - Visual Studio 2022 / 2026（MSVC C++17 与 Windows SDK `10.0.22000+`）
   - CMake `>= 3.21` 与 Ninja
   - Node.js（可选，仅用于提交前执行 `node --check` 校验前端脚本语法）
3. **运行期依赖**：WebView2 Runtime、`pi` CLI、`git`

详细构建命令见 [README.md](../README.md)。

---

## 编码与提交约定

### C++ 源码（`src/`）
- **文件编码**：所有 `.cpp` / `.h` 文件使用 **无 BOM 的 UTF-8**，`CMakeLists.txt` 已为 MSVC 启用 `/utf-8`、`NOMINMAX` 与 `/W4`。
- **异常边界**：WRL COM 回调与后台线程中**绝不允许未捕获异常逃逸**（否则会直接触发 `std::terminate`），新增线程入口或 COM 回调必须有 `try/catch` 兜底。
- **字符编码边界**：来自子进程（`git`、`pi` stderr）或外部文本的字节流进入 `nlohmann::json` 前必须经过 `ToValidUtf8()` 清洗。
- **IPC 契约同步**：新增或修改 `window.pi` 方法时，必须同步更新：
  1. [`src/bridge_contract.h`](../src/bridge_contract.h)（参数定义与 `kMethods` 校验表）
  2. [`src/bridge.cpp`](../src/bridge.cpp)（处理逻辑）
  3. [`web/pi-shim.js`](../web/pi-shim.js)（前端暴露方法）

### 前端源码（`web/`）
- 保持零构建工具的原生 ES 模块/脚本风格，不引入需要打包器才能运行的前端构建步骤。
- 所有插入 DOM 的外部内容（Markdown 渲染结果、文件路径、错误文本）必须使用 `DOMPurify.sanitize`、`textContent` 或 `escapeHtml()` 转义，保持 `index.html` 的 CSP 约束。

---

## 提交前自检

在提交代码前，请至少在 VS x64 开发环境下跑通以下检查：

```powershell
# 1. 前端脚本语法检查
node --check web/renderer.js
node --check web/pi-shim.js

# 2. Release 与 Debug 构建（确保 0 警告）
cmake --preset ninja-release
cmake --build --preset ninja-release
cmake --preset ninja-debug
cmake --build --preset ninja-debug

# 3. 运行 CTest 单元测试
ctest --test-dir build/ninja-release --output-on-failure
```

同时确保不要将本地 `build/`、`out/`、IDE 缓存或个人路径信息提交进仓库。
