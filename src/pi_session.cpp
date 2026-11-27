#include "pi_session.h"
#include "util.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstring>
#include <cwchar>

using json = nlohmann::json;

namespace {
constexpr size_t STDERR_TAIL_LINES = 40;

// 安全取字符串字段：缺失 / null / 非字符串都返回 def（ value() 对异型字段会抛异常）
std::string FieldStr(const json& rec, const char* key, const std::string& def) {
	auto it = rec.find(key);
	if (it == rec.end() || !it->is_string()) return def;
	return it->get<std::string>();
}

} // namespace

PiSession::~PiSession() {
	stop();
}

bool PiSession::start(const std::wstring& piPath, const std::wstring& cwd,
	const std::vector<std::wstring>& extraArgs, EventCb onEvent, ExitCb onExit, std::string* errOut,
	const std::vector<std::pair<std::wstring, std::wstring>>& extraEnv) {
	onEvent_ = std::move(onEvent);
	onExit_ = std::move(onExit);
	// 防重复启动：直接对仍 joinable 的 thread 赋值 / 覆盖 proc_ 会 terminate
	// 或泄漏旧进程。bridge 目前每次都先 stop()，但这里自保一层。
	if (proc_ || readerThread_.joinable() || stderrThread_.joinable() || timeoutThread_.joinable()) {
		stop();
	}
	stopping_ = false;
	pending_.clear();
	stderrTail_.clear();

	SECURITY_ATTRIBUTES sa{};
	sa.nLength = sizeof(sa);
	sa.bInheritHandle = TRUE;

	HANDLE inRead = nullptr, inWrite = nullptr, outRead = nullptr, outWrite = nullptr, errRead = nullptr, errWrite = nullptr;
	// 三根管道逐条创建：任一步失败要把已拿到的句柄全部关掉。
	// 原先写成 && 短路链，失败时前面成功创建的对端句柄无人回收 —— 每次
	// 启动失败泄漏 2~4 个句柄。
	auto closeAll = [&]() {
		for (HANDLE* h : { &inRead, &inWrite, &outRead, &outWrite, &errRead, &errWrite }) {
			if (*h) { CloseHandle(*h); *h = nullptr; }
		}
	};
	BOOL ok = CreatePipe(&inRead, &inWrite, &sa, 0) && SetHandleInformation(inWrite, HANDLE_FLAG_INHERIT, 0);
	ok = ok && CreatePipe(&outRead, &outWrite, &sa, 0) && SetHandleInformation(outRead, HANDLE_FLAG_INHERIT, 0);
	ok = ok && CreatePipe(&errRead, &errWrite, &sa, 0) && SetHandleInformation(errRead, HANDLE_FLAG_INHERIT, 0);
	if (!ok) {
		closeAll();
		if (errOut) *errOut = "创建管道失败";
		return false;
	}

	std::wstring args = L"--mode rpc";
	for (const auto& a : extraArgs) args += L" \"" + a + L"\"";
	std::wstring cmdMutable = FormatExecutableCommand(piPath, args);

	// Job Object： 应用退出/崩溃时由系统连带清理 pi 派生的工具/MCP 子进程
	if (job_) {
		CloseHandle(job_);
		job_ = nullptr;
	}
	job_ = CreateJobObjectW(nullptr, nullptr);
	if (job_) {
		JOBOBJECT_EXTENDED_LIMIT_INFORMATION jinfo{};
		jinfo.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
		if (!SetInformationJobObject(job_, JobObjectExtendedLimitInformation, &jinfo, sizeof(jinfo))) {
			CloseHandle(job_);
			job_ = nullptr;
		}
	}

	STARTUPINFOW si{};
	si.cb = sizeof(si);
	si.dwFlags = STARTF_USESTDHANDLES;
	si.hStdInput = inRead;
	si.hStdOutput = outWrite;
	si.hStdError = errWrite;
	PROCESS_INFORMATION pi{};

	// 构造子进程环境块（ 继承当前环境 + extraEnv 覆盖/追加）
	std::vector<wchar_t> envBlock;
	{
		std::vector<std::wstring> entries;
		LPWCH cur = GetEnvironmentStringsW();
		if (cur) {
			for (LPWCH p = cur; *p; p += wcslen(p) + 1) {
				std::wstring e(p);
				bool replaced = false;
				for (const auto& [k, v] : extraEnv) {
					if (e.size() > k.size() && _wcsnicmp(e.c_str(), k.c_str(), k.size()) == 0 && e[k.size()] == L'=') {
						entries.push_back(k + L"=" + v);
						replaced = true;
						break;
					}
				}
				if (!replaced) entries.push_back(e);
			}
			FreeEnvironmentStringsW(cur);
		}
		for (const auto& [k, v] : extraEnv) {
			bool present = false;
			for (const auto& e : entries) {
				if (e.size() > k.size() && _wcsnicmp(e.c_str(), k.c_str(), k.size()) == 0 && e[k.size()] == L'=') { present = true; break; }
			}
			if (!present) entries.push_back(k + L"=" + v);
		}
		for (const auto& e : entries) {
			envBlock.insert(envBlock.end(), e.begin(), e.end());
			envBlock.push_back(L'\0');
		}
		envBlock.push_back(L'\0');
	}

	ok = CreateProcessW(nullptr, cmdMutable.data(), nullptr, nullptr, TRUE,
		CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | (job_ ? CREATE_SUSPENDED : 0), envBlock.data(),
		cwd.empty() ? nullptr : cwd.c_str(), &si, &pi);
	CloseHandle(inRead);
	CloseHandle(outWrite);
	CloseHandle(errWrite);
	if (!ok) {
		CloseHandle(inWrite);
		CloseHandle(outRead);
		CloseHandle(errRead);
		if (job_) {
			CloseHandle(job_);
			job_ = nullptr;
		}
		if (errOut) *errOut = "启动 pi 失败（ " + WideToUtf8(piPath) + "）";
		return false;
	}
	if (job_) {
		// 先加入 Job 再恢复运行， 避免 pi 在加入前就派生进程
		if (!AssignProcessToJobObject(job_, pi.hProcess)) {
			LogLine("session start: AssignProcessToJobObject failed");
			CloseHandle(job_);
			job_ = nullptr;
		}
		ResumeThread(pi.hThread);
	}
	proc_ = pi.hProcess;
	CloseHandle(pi.hThread);
	stdinWrite_ = inWrite;
	stdoutRead_ = outRead;
	stderrRead_ = errRead;
	running_ = true;
	LogLine("session start: spawned pid=" + std::to_string(pi.dwProcessId));

	// 线程体统一包一层兜底：线程函数里任何未捕获异常（bad_alloc、逻辑错误）
	// 逃出去都是 std::terminate —— 整个宿主进程消失，且日志里什么都看不到。
	auto guard = [](const char* name, auto fn) {
		return [name, fn]() {
			try {
				fn();
			} catch (const std::exception& e) {
				LogLine(std::string("session ") + name + " thread exception: " + e.what());
			} catch (...) {
				LogLine(std::string("session ") + name + " thread unknown exception");
			}
		};
	};
	readerThread_ = std::thread(guard("reader", [this]() { readerLoop(); }));
	stderrThread_ = std::thread(guard("stderr", [this]() { stderrLoop(); }));
	stopTimeout_ = false;
	timeoutThread_ = std::thread(guard("timeout", [this]() { timeoutLoop(); }));
	return true;
}

void PiSession::readerLoop() {
	std::string buffer;
	char chunk[8192];
	// 遗留的局部行
	auto flushLine = [this, &buffer](size_t idx) {
		std::string line = buffer.substr(0, idx);
		buffer.erase(0, idx + 1);
		if (!line.empty() && line.back() == '\r') line.pop_back();
		if (!line.empty()) handleLine(line);
	};

	for (;;) {
		DWORD read = 0;
		BOOL ok = ReadFile(stdoutRead_, chunk, sizeof(chunk), &read, nullptr);
		if (!ok || read == 0) break;
		buffer.append(chunk, read);
		// 只按 LF 分帧（ 不认 U+2028/U+2029 —— 字节层面天然安全）
		for (;;) {
			size_t idx = buffer.find('\n');
			if (idx == std::string::npos) break;
			flushLine(idx);
		}
		// 帧长上限：对端若写一条不带换行的超大 JSON（或恶意内容），buffer 会
		// 无界增长直到 OOM。超限就丢弃这段残帧并记日志 —— 丢掉一条异常记录
		// 远好过整个宿主被杀。
		constexpr size_t kMaxLineBytes = 64u * 1024 * 1024;
		if (buffer.size() > kMaxLineBytes) {
			LogLine("session reader: oversized frame dropped (" + std::to_string(buffer.size()) + " bytes)");
			buffer.clear();
		}
	}

	// stdout 关闭 → 进程即将退出；稍等片刻让进程完成收尾再取真实退出码
	LogLine("session reader: stdout closed");
	if (proc_) WaitForSingleObject(proc_, 500);
	DWORD code = 0;
	GetExitCodeProcess(proc_, &code);
	running_ = false;
	{
		std::lock_guard<std::mutex> lock(pendingMtx_);
		for (auto& [id, p] : pending_) {
			if (p.cb) {
				try {
					p.cb(false, "", "pi 进程已退出");
				} catch (const std::exception& e) {
					LogLine(std::string("session reader: pending cb exception: ") + e.what());
				} catch (...) {
					LogLine("session reader: pending cb unknown exception");
				}
			}
		}
		pending_.clear();
	}
	if (!stopping_ && onExit_) {
		// 取一份快照再回调：stderrLoop 线程仍在写 stderrTail_，
		// 传引用会让回调侧（序列化进 JSON，耗时不定）与写入竞争。
		std::string tailSnapshot;
		{
			std::lock_guard<std::mutex> lock(stderrMtx_);
			tailSnapshot = stderrTail_;
		}
		try {
			onExit_((int)code, tailSnapshot);
		} catch (const std::exception& e) {
			LogLine(std::string("session reader: onExit exception: ") + e.what());
		} catch (...) {
			LogLine("session reader: onExit unknown exception");
		}
	}
}

void PiSession::stderrLoop() {
	char chunk[4096];
	std::string buffer;
	DWORD read = 0;
	// 只收集尾部行； 锁只在追加时持有， 避免与退出回调互锁
	while (ReadFile(stderrRead_, chunk, sizeof(chunk), &read, nullptr) && read > 0) {
		buffer.append(chunk, read);
		size_t pos;
		while ((pos = buffer.find('\n')) != std::string::npos) {
			std::string line = buffer.substr(0, pos);
			buffer.erase(0, pos + 1);
			if (!line.empty() && line.back() == '\r') line.pop_back();
			if (!line.empty()) {
				std::lock_guard<std::mutex> lock(stderrMtx_);
				stderrTail_ += ToValidUtf8(line) + "\n";
				size_t lines = (size_t)std::count(stderrTail_.begin(), stderrTail_.end(), '\n');
				if (lines > STDERR_TAIL_LINES) {
					size_t cut = stderrTail_.find('\n');
					stderrTail_.erase(0, cut + 1);
				}
			}
		}
	}
	// 刷出末尾不带换行的残余错误行
	if (!buffer.empty() && buffer.back() == '\r') buffer.pop_back();
	if (!buffer.empty()) {
		std::lock_guard<std::mutex> lock(stderrMtx_);
		stderrTail_ += ToValidUtf8(buffer) + "\n";
		size_t lines = (size_t)std::count(stderrTail_.begin(), stderrTail_.end(), '\n');
		if (lines > STDERR_TAIL_LINES) {
			size_t cut = stderrTail_.find('\n');
			stderrTail_.erase(0, cut + 1);
		}
	}
}

void PiSession::timeoutLoop() {
	while (!stopTimeout_) {
		std::this_thread::sleep_for(std::chrono::milliseconds(100));
		if (stopTimeout_) return;
		std::vector<std::pair<RespCb, std::string>> expired;
		{
			std::lock_guard<std::mutex> lock(pendingMtx_);
			auto now = std::chrono::steady_clock::now();
			for (auto it = pending_.begin(); it != pending_.end();) {
				if (it->second.hasDeadline && now >= it->second.deadline) {
					expired.emplace_back(std::move(it->second.cb), it->second.type);
					it = pending_.erase(it);
				} else {
					++it;
				}
			}
		}
		for (auto& [cb, type] : expired) {
			if (!cb) continue;
			try {
				cb(false, "", "命令超时：" + (type.empty() ? std::string("unknown") : type));
			} catch (const std::exception& e) {
				LogLine(std::string("session timeout cb exception: ") + e.what());
			} catch (...) {
				LogLine("session timeout cb unknown exception");
			}
		}
	}
}

void PiSession::handleLine(const std::string& line) {
	// stdout 上是对端进程写的任意 JSONL：除"非法 JSON"外，字段缺失/null/异型同样会出现。
	// nlohmann 的 value()/get<> 对这类输入会抛异常，而本函数跑在读取线程上，
	// 异常逃出去就是 std::terminate（整个宿主崩溃）——所以整段兜底 + 一律走安全取值。
	try {
		json rec = json::parse(line, nullptr, false);
		if (rec.is_discarded() || !rec.is_object()) return;
		std::string type = FieldStr(rec, "type", "");
		if (type == "response" && rec.contains("id") && rec["id"].is_string()) {
			std::string idStr = rec["id"].get<std::string>();
			if (idStr.rfind("req-", 0) == 0) {
				long long id = 0;
				try { id = std::stoll(idStr.substr(4)); } catch (...) { id = -1; }
				RespCb cb;
				{
					std::lock_guard<std::mutex> lock(pendingMtx_);
					auto it = pending_.find(id);
					if (it != pending_.end()) {
						cb = std::move(it->second.cb);
						pending_.erase(it);
					}
				}
				if (cb) {
					auto successIt = rec.find("success");
					const bool success = successIt != rec.end() && successIt->is_boolean() && successIt->get<bool>();
					if (success) {
						cb(true, line, "");
					} else {
						std::string error = FieldStr(rec, "error", "");
						if (error.empty()) {
							auto errIt = rec.find("error");
							if (errIt != rec.end() && !errIt->is_null() && !errIt->is_string()) error = errIt->dump();
						}
						if (error.empty()) error = "命令失败";
						cb(false, "", error);
					}
					return;
				}
			}
		}
		if (onEvent_) onEvent_(line);
	} catch (const std::exception& e) {
		LogLine(std::string("session handleLine: exception (line dropped): ") + e.what());
	} catch (...) {
		LogLine("session handleLine: unknown exception (line dropped)");
	}
}

void PiSession::request(const std::string& commandJson, RespCb cb, int timeoutMs) {
	if (!running_) {
		if (cb) cb(false, "", "pi 进程未在运行");
		return;
	}
	json cmd = json::parse(commandJson, nullptr, false);
	if (cmd.is_discarded() || !cmd.is_object()) {
		if (cb) cb(false, "", "命令 JSON 无效");
		return;
	}
	long long id = nextId_++;
	cmd["id"] = "req-" + std::to_string(id);
	std::string type;
	auto typeIt = cmd.find("type");
	if (typeIt != cmd.end() && typeIt->is_string()) type = typeIt->get<std::string>();
	Pending pending;
	pending.cb = std::move(cb);
	pending.type = type;
	if (timeoutMs > 0) {
		pending.deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);		pending.hasDeadline = true;
	}
	RespCb lostCb; // 复核失败时要回调的回调（出锁后再调，避免重入死锁）
	{
		std::lock_guard<std::mutex> lock(pendingMtx_);
		// 复核 running_：与上面那次检查之间存在窗口 —— reader 线程可能刚好
		// 置 false、清空 pending_ 并退出。此时插入的条目再也不会有 response，
		// timeoutMs==0 时也不会超时 → 回调/jsId/Promise 全部永久泄漏。
		if (!running_) {
			lostCb = std::move(pending.cb);
		} else {
			pending_[id] = std::move(pending);
		}
	}
	if (lostCb) {
		try {
			lostCb(false, "", "pi 进程已退出");
		} catch (...) { /* 忽略回调异常 */ }
		return;
	}
	std::string line = cmd.dump() + "\n";
	DWORD written = 0;
	bool writeOk = false;
	{
		std::lock_guard<std::mutex> lock(stdinMtx_);
		if (running_ && stdinWrite_ != INVALID_HANDLE_VALUE) {
			writeOk = WriteFile(stdinWrite_, line.data(), (DWORD)line.size(), &written, nullptr) != FALSE;
		}
	}
	// 写失败（pi 刚崩、写端已断）必须把 pending 摘掉并回调错误。
	// 不处理的话这条命令永远等不到 response，timeoutMs==0 时也不会超时，
	// 前端 `await command(...)` 就永久挂起。
	if (!writeOk) {
		RespCb failed;
		{
			std::lock_guard<std::mutex> lock(pendingMtx_);
			auto it = pending_.find(id);
			if (it != pending_.end()) {
				failed = std::move(it->second.cb);
				pending_.erase(it);
			}
		}
		if (failed) {
			try {
				failed(false, "", "写入 pi 失败（进程可能已退出）");
			} catch (...) { /* 忽略回调异常 */ }
		}
	}
}

void PiSession::sendRaw(const std::string& recordJson) {
	std::string line = recordJson + "\n";
	DWORD written = 0;
	std::lock_guard<std::mutex> lock(stdinMtx_);
	if (!running_ || stdinWrite_ == INVALID_HANDLE_VALUE) return;
	if (!WriteFile(stdinWrite_, line.data(), (DWORD)line.size(), &written, nullptr)) {
		LogLine("session sendRaw: WriteFile failed");
	}
}

void PiSession::stop() {
	// 幂等：没有进程也没有线程时直接返回；否则一定要走完 join ——
	// 提前 return 会留下 joinable thread，下次 start 赋值时就 terminate。
	if (!proc_ && !readerThread_.joinable() && !stderrThread_.joinable() && !timeoutThread_.joinable()) return;
	running_ = false;
	stopTimeout_ = true;
	stopping_ = true;
	{
		std::lock_guard<std::mutex> lock(stdinMtx_);
		if (stdinWrite_ != INVALID_HANDLE_VALUE) {
			CloseHandle(stdinWrite_);
			stdinWrite_ = INVALID_HANDLE_VALUE;
		}
	}
	if (proc_) {
		// 优雅退出的等待时长：这是 UI 线程上的同步调用（切项目 / 新建对话都会走到），
		// 5s 太长 —— 用户会觉得点了没反应。本地进程关掉 stdin 后通常百毫秒内退出，
		// 1.5s 足够；超时就强杀（安全：会话状态已由 pi 落盘）。
		DWORD wait = WaitForSingleObject(proc_, 1500);
		if (wait != WAIT_OBJECT_0) {
			// WAIT_TIMEOUT 与 WAIT_FAILED 都要强杀：否则 join 会永久挂住
			if (job_) TerminateJobObject(job_, 1);
			else TerminateProcess(proc_, 1);
			WaitForSingleObject(proc_, 800);
		} else if (job_) {
			// pi 本体已退出，但工具/MCP 孙进程可能仍持有继承的 stdout/stderr 写端；
			// 必须在 join 读线程前清理整个 Job，否则 readerThread_/stderrThread_ 会永久卡在 ReadFile。
			TerminateJobObject(job_, 0);
		}
	}
	if (readerThread_.joinable()) readerThread_.join();
	if (stderrThread_.joinable()) stderrThread_.join();
	if (timeoutThread_.joinable()) timeoutThread_.join();
	if (proc_) {
		CloseHandle(proc_);
		proc_ = nullptr;
	}
	if (stdoutRead_ != INVALID_HANDLE_VALUE) { CloseHandle(stdoutRead_); stdoutRead_ = INVALID_HANDLE_VALUE; }
	if (stderrRead_ != INVALID_HANDLE_VALUE) { CloseHandle(stderrRead_); stderrRead_ = INVALID_HANDLE_VALUE; }
	if (job_) {
		CloseHandle(job_);
		job_ = nullptr;
	}
}

bool PiSession::running() const {
	return running_;
}