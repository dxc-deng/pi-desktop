// bridge.h — WebView2 ↔ 宿主 桥接：方法分发 + 事件推送
#pragma once

#include <windows.h>
#include <wrl.h>
#include <WebView2.h>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "pi_session.h"
#include "sessions_store.h"
#include "file_watch.h"

// 自定义消息： 载荷均为堆上 std::string*（ 窗口过程负责 delete）
constexpr UINT WM_APP_PI_EVENT = WM_APP + 1;     // {kind,payload} 事件转发给 JS
constexpr UINT WM_APP_BRIDGE_REPLY = WM_APP + 2; // invoke 应答转发给 JS

// git 后台任务：一次 diff/status/discard 请求。
// cwd 在入队时复制（UI 线程写 sessionCwd，工作线程不能直接读 AppState）。
struct GitJob {
	nlohmann::json jsId;
	std::string method;  // git:status | git:diff | git:discard | files:tree
	std::wstring cwd;
	std::string path;
	std::string origPath; // discard 的 rename 原路径（可选）
	bool staged = false;
};

struct AppState {
	HWND hwnd = nullptr;
	Microsoft::WRL::ComPtr<ICoreWebView2> webview;
	PiSession session;
	std::wstring sessionCwd;
	std::wstring sessionPath; // 空 = 新会话
	bool sessionActive = false;
	RecentsStore recents;

	// sessions:list 后台扫描（读全部会话文件前缀，可能上百毫秒~数秒，不能占 UI 线程）
	std::mutex sessionsMtx_;
	std::condition_variable sessionsCv_;
	std::vector<std::pair<nlohmann::json, std::wstring>> sessionsPending_; // 待应答请求 {jsId, projectCwd}
	std::thread sessionsWorker_;
	bool sessionsShutdown_ = false; // 由 sessionsMtx_ 保护
	void EnsureSessionsWorker();    // 首次 sessions:list 时启动（UI 线程调用）
	void StopSessionsWorker();      // WM_CLOSE 时调用：置退出标志、唤醒并 join

	// git 后台任务（独立一套：diff 请求不能排在会话扫描后面）
	std::mutex gitMtx_;
	std::condition_variable gitCv_;
	std::vector<GitJob> gitPending_;
	std::thread gitWorker_;
	bool gitShutdown_ = false;
	void EnsureGitWorker();
	void StopGitWorker();

	// 项目目录监听（前端打开文件树时才启动，关闭时停止）
	FileWatcher watcher;
};

// 处理一条来自 JS 的 invoke（ JSON: {id, method, params}）， 结果经 PostMessage 回投
void BridgeHandleMessage(AppState& app, const std::string& messageJson);

// 把任意 JSON 字符串作为消息推给 JS（ UI 线程调用）
void PostJsonToWeb(AppState& app, const std::string& json);
void PostJsonToWeb(AppState& app, const std::wstring& json);