// file_watch.h — 项目目录变更监听（Windows 原生 ReadDirectoryChangesW）
//
// 参考项目用 chokidar（Node 库），本宿主没有 Node 运行时，改用系统 API。
// 设计取舍：
//  - 只监听一棵目录树（项目根），不递归多目录 —— ReadDirectoryChangesW 自带子树监听
//  - 事件只做「有变化」通知，不尝试描述具体改了什么：前端重新扫描比增量维护更可靠，
//    而且这里的目标只是"别让树显示过期数据"
//  - 防抖合批：编辑器保存一次会触发多条事件，攒 300ms 再通知一次
#pragma once

#include <windows.h>
#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

class FileWatcher {
public:
	using ChangeCb = std::function<void()>; // 在监听线程触发；调用方负责切到 UI 线程

	FileWatcher() = default;
	~FileWatcher();
	FileWatcher(const FileWatcher&) = delete;
	FileWatcher& operator=(const FileWatcher&) = delete;

	// 开始监听 root 下的所有变更。重复调用会先停掉旧的。
	// 返回 true 表示变更通知已"武装"（首个 ReadDirectoryChangesW 成功），
	// 而不是仅仅线程起来了 —— 否则前端以为在监听、实际可能还在重试或已放弃。
	bool start(const std::wstring& root, ChangeCb onChange);
	void stop();
	bool running() const { return running_; }
	std::wstring root() const;

private:
	void loop();
	void CleanupHandles();

	HANDLE dir_ = INVALID_HANDLE_VALUE;
	HANDLE stopEvent_ = nullptr;
	std::thread thread_;
	std::atomic<bool> running_{ false };
	std::atomic<bool> armed_{ false }; // 首个 ReadDirectoryChangesW 已成功
	ChangeCb onChange_;
	mutable std::mutex rootMtx_;
	std::wstring root_;
};
