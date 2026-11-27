#include "file_watch.h"
#include "util.h"

#include <chrono>
#include <thread>
#include <vector>

namespace {

// 编辑器保存一个文件通常触发 3~5 条事件（写临时文件 → 改名 → 删旧）。
// 攒一小段时间再通知，避免前端连续重扫。
constexpr DWORD kDebounceMs = 300;
constexpr DWORD kBufferBytes = 64 * 1024;

bool SkipWatchedDir(const std::wstring& name) {
	if (name.empty() || name[0] == L'.') return true;
	static const wchar_t* kSkip[] = {
		L"node_modules", L"build", L"release", L"dist", L"out", L"target",
		L"coverage", L"__pycache__", L"venv"
	};
	for (const wchar_t* s : kSkip) {
		if (_wcsicmp(name.c_str(), s) == 0) return true;
	}
	return false;
}

} // namespace

FileWatcher::~FileWatcher() {
	stop();
}

std::wstring FileWatcher::root() const {
	std::lock_guard<std::mutex> lock(rootMtx_);
	return root_;
}

bool FileWatcher::start(const std::wstring& root, ChangeCb onChange) {
	// 无条件先停：stop() 自己保证幂等（见实现），且必须 join 掉旧线程 ——
	// 对仍 joinable 的 std::thread 赋值会直接 std::terminate。
	stop();
	if (root.empty() || !DirExists(root)) return false;

	// FILE_FLAG_BACKUP_SEMANTICS 才能对目录开句柄；OVERLAPPED 让它可被取消
	HANDLE dir = CreateFileW(root.c_str(), FILE_LIST_DIRECTORY,
		FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
		FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr);
	if (dir == INVALID_HANDLE_VALUE) {
		LogLine("watcher: CreateFileW failed for " + WideToUtf8(root));
		return false;
	}

	// 手动重置事件：循环里每次 ResetEvent 重新等待
	HANDLE stopEv = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	if (!stopEv) {
		CloseHandle(dir);
		return false;
	}

	dir_ = dir;
	stopEvent_ = stopEv;
	onChange_ = std::move(onChange);
	{
		std::lock_guard<std::mutex> lock(rootMtx_);
		root_ = root;
	}
	running_ = true;
	armed_ = false;
	thread_ = std::thread(&FileWatcher::loop, this);

	// 预热：对刚打开的目录句柄做一次枚举。
	// Windows 上新建目录的句柄在首次 I/O 前，ReadDirectoryChangesW 可能漏掉
	// 紧接着发生的若干变更（实测：目录刚建好就写入文件，第一批事件收不到）。
	{
		WIN32_FIND_DATAW fd{};
		HANDLE h = FindFirstFileW((root + L"\\*").c_str(), &fd);
		if (h != INVALID_HANDLE_VALUE) FindClose(h);
	}

	// 等通知真正武装起来再返回：loop() 里首次 ReadDirectoryChangesW 可能
	// 需要重试，前端不该在"以为在监听、实际还没武装"的窗口里做判断。
	for (int i = 0; i < 100 && running_ && !armed_; ++i) {
		std::this_thread::sleep_for(std::chrono::milliseconds(20));
	}
	if (!armed_) {
		LogLine("watcher: start() gave up waiting for armed state");
		stop();
		return false;
	}

	LogLine("watcher: started on " + WideToUtf8(root));
	return true;
}

void FileWatcher::stop() {
	// 无条件执行完整清理流程，不依赖 running_ 的旧值做提前返回：
	// 之前用 `running_.exchange(false)` 做幂等判断，结果 start() 先把 running_
	// 置 false 再调 stop() 时，stop 会跳过 SetEvent/join 直接关句柄 ——
	// 旧线程永远醒不来，且 start() 随后对 joinable thread 赋值 → terminate。
	running_ = false;
	if (stopEvent_) SetEvent(stopEvent_);
	// 先取消挂起的异步 I/O，否则 loop() 可能卡在 Wait 上，join() 死等
	if (dir_ != INVALID_HANDLE_VALUE) CancelIoEx(dir_, nullptr);
	if (thread_.joinable()) thread_.join();
	CleanupHandles();
}

void FileWatcher::CleanupHandles() {
	armed_ = false;
	if (dir_ != INVALID_HANDLE_VALUE) {
		CloseHandle(dir_);
		dir_ = INVALID_HANDLE_VALUE;
	}
	if (stopEvent_) {
		CloseHandle(stopEvent_);
		stopEvent_ = nullptr;
	}
	onChange_ = nullptr;
}

void FileWatcher::loop() {
	std::vector<BYTE> buffer(kBufferBytes);
	OVERLAPPED ov{};
	ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	if (!ov.hEvent) return;

	auto issue = [&]() -> BOOL {
		return ReadDirectoryChangesW(dir_, buffer.data(), (DWORD)buffer.size(), TRUE,
			FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
				FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE,
			nullptr, &ov, nullptr);
	};

	// 首次请求可能因上一个实例的句柄尚未完全释放而失败（ERROR_ACCESS_DENIED）。
	// 重试若干次再放弃，避免刚 stop 完又 start 时丢掉整个监听。
	BOOL pending = FALSE;
	for (int i = 0; i < 10 && running_; ++i) {
		pending = issue();
		if (pending) break;
		const DWORD err = GetLastError();
		if (err != ERROR_ACCESS_DENIED && err != ERROR_SHARING_VIOLATION) {
			LogLine("watcher: initial ReadDirectoryChangesW failed err=" + std::to_string((unsigned)err));
			break;
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(80));
	}
	if (!pending) {
		LogLine("watcher: could not arm change notification, giving up");
		ResetEvent(ov.hEvent);
		CloseHandle(ov.hEvent);
		return;
	}
	armed_ = true; // 通知已武装；start() 在等这个

	while (running_) {
		if (!pending) {
			// 请求没发出去（极少见）：退化成低频轮询，避免线程空转
			LogLine("watcher: ReadDirectoryChangesW failed, err=" + std::to_string((unsigned)GetLastError()));
			WaitForSingleObject(stopEvent_, 1000);
			if (!running_) break;
			pending = issue();
			continue;
		}

		HANDLE waits[2] = { ov.hEvent, stopEvent_ };
		DWORD w = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
		if (w == WAIT_OBJECT_0 + 1 || !running_) break; // 收到停止信号

		if (w == WAIT_OBJECT_0) {
			DWORD bytes = 0;
			if (!GetOverlappedResult(dir_, &ov, &bytes, FALSE) || bytes == 0) {
				const DWORD err = GetLastError();
				LogLine("watcher: GetOverlappedResult failed bytes=" + std::to_string(bytes) + " err=" + std::to_string((unsigned)err));
				// 缓冲区溢出（短时间内变更太多）也当作"有变化"处理
				if (err == ERROR_NOTIFY_ENUM_DIR) {
					// 通知前端一次全量重扫，但不清空 UI
					if (onChange_ && running_) {
						try { onChange_(); } catch (...) { /* 忽略 */ }
					}
				}
				ResetEvent(ov.hEvent);
				pending = issue();
				continue;
			}

			// 判断这批事件是否值得通知：跳过我们关心的目录（依赖/构建产物）里的变化，
			// 否则 npm install 或编译会让树疯狂刷新。
			// 用 bytes 做边界校验：链表结构由驱动保证，但驱动异常或缓冲区被
			// 截断时只靠 NextEntryOffset 就是越界读。
			bool meaningful = false;
			const BYTE* base = buffer.data();
			const BYTE* end = base + bytes;
			const BYTE* p = base;
			while (p + sizeof(FILE_NOTIFY_INFORMATION) <= end) {
				auto* info = reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(p);
				const BYTE* nameEnd = reinterpret_cast<const BYTE*>(info->FileName) + info->FileNameLength;
				if (nameEnd > end) break; // 越界：丢弃这批剩余内容
				std::wstring name(info->FileName, info->FileNameLength / sizeof(WCHAR));
				// 取路径的第一段判断是否在被跳过的目录里
				size_t slash = name.find_first_of(L"\\/");
				std::wstring first = slash == std::wstring::npos ? name : name.substr(0, slash);
				if (slash == std::wstring::npos || !SkipWatchedDir(first)) meaningful = true;
				if (info->NextEntryOffset == 0) break;
				p += info->NextEntryOffset;
			}

			ResetEvent(ov.hEvent);
			pending = issue();

			if (meaningful && onChange_ && running_) {
				// 防抖：期间若又来变化，继续等；只有安静满 kDebounceMs 才通知一次
				bool stopped = false;
				for (;;) {
					DWORD w2 = WaitForMultipleObjects(2, waits, FALSE, kDebounceMs);
					if (w2 == WAIT_OBJECT_0 + 1 || !running_) { stopped = true; break; }
					if (w2 != WAIT_OBJECT_0) break; // 超时 = 安静了
					DWORD b2 = 0;
					GetOverlappedResult(dir_, &ov, &b2, FALSE);
					ResetEvent(ov.hEvent);
					pending = issue();
				}
				if (stopped) break;
				LogLine("watcher: change detected, notifying");
				try { onChange_(); } catch (...) { /* 忽略回调异常，不能带崩监听线程 */ }
			}
		}
	}

	if (pending) CancelIoEx(dir_, &ov);
	ResetEvent(ov.hEvent);
	CloseHandle(ov.hEvent);
	LogLine("watcher: loop exited");
}
