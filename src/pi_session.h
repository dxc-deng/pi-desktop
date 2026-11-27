// pi_session.h — pi --mode rpc 子进程封装
// 协议红线（ 与 Electron 版 pi-session.js 一致）：
//  - JSONL 只按 LF 切分， 剥前导 CR（ ReadFile 字节流自行分帧）
//  - 持续读 stdout， 防 backpressure 卡死 pi
//  - 命令带 id（ req-N）， response 按 id 关联； 其余记录全部作为事件
//  - 优雅停止： 关 stdin → 等 5s → TerminateJobObject（ 连带工具孙进程）
#pragma once

#include <windows.h>
#include <atomic>
#include <chrono>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <cstdint>

class PiSession {
public:
	// 事件回调（ 在读取线程触发； 调用方负责切换到 UI 线程）
	using EventCb = std::function<void(const std::string& rawJsonLine)>;
	// 进程意外退出（ 同样在读取线程触发）
	using ExitCb = std::function<void(int exitCode, const std::string& stderrTail)>;
	// 命令响应： ok=true 时 jsonResponse 为完整 response 记录； ok=false 时 error 为错误消息
	using RespCb = std::function<void(bool ok, const std::string& jsonResponse, const std::string& error)>;

	PiSession() = default;
	~PiSession();
	PiSession(const PiSession&) = delete;
	PiSession& operator=(const PiSession&) = delete;

	bool start(const std::wstring& piPath, const std::wstring& cwd, const std::vector<std::wstring>& extraArgs,
		EventCb onEvent, ExitCb onExit, std::string* errOut,
		const std::vector<std::pair<std::wstring, std::wstring>>& extraEnv = {});
	// 发送命令（ 自动加 id）； commandJson 为不含 id 的 JSON 对象字符串
	// timeoutMs > 0 时由后台看门狗在超时后回调 cb(false, ...)， 避免 pending 永久滞留
	void request(const std::string& commandJson, RespCb cb, int timeoutMs = 0);
	void sendRaw(const std::string& recordJson);
	void stop(); // 优雅关闭
	bool running() const;
	// 注意：不提供 stderrTail() 访问器。stderrTail_ 由 stderrLoop 线程写入，
	// 退出时只在持有 stderrMtx_ 的前提下通过 onExit 回调传出快照；
	// 对外暴露无锁引用会让调用方读到撕裂字符串。

private:
	void readerLoop();
	void stderrLoop();
	void timeoutLoop();
	void handleLine(const std::string& line);

	HANDLE proc_ = nullptr;
	HANDLE job_ = nullptr; // Kill-on-close job： pi 及其派生进程整棵树
	HANDLE stdinWrite_ = INVALID_HANDLE_VALUE;
	HANDLE stdoutRead_ = INVALID_HANDLE_VALUE;
	HANDLE stderrRead_ = INVALID_HANDLE_VALUE;
	std::mutex stdinMtx_;

	std::thread readerThread_;
	std::thread stderrThread_;
	std::thread timeoutThread_;
	EventCb onEvent_;
	ExitCb onExit_;

	struct Pending {
		RespCb cb;
		std::string type;
		std::chrono::steady_clock::time_point deadline;
		bool hasDeadline = false;
	};
	std::map<long long, Pending> pending_;
	std::mutex pendingMtx_;
	long long nextId_ = 1;

	std::string stderrTail_;
	std::mutex stderrMtx_;
	std::atomic<bool> stopping_{ false };
	std::atomic<bool> running_{ false };
	std::atomic<bool> stopTimeout_{ false };
};