// sessions_store.h — pi 会话文件扫描 + 最近项目（ 与 Electron 版 sessions-store.js 等价）
#pragma once

#include <string>
#include <vector>
#include <cstdint>
#include <mutex>
#include <nlohmann/json.hpp>

struct SessionInfo {
	std::wstring file;
	std::wstring cwd;
	std::string id;
	std::string name;    // 空 = 未命名
	std::string snippet; // 首条用户消息摘要
	uint64_t mtime = 0;  // ms
};

// 列出全部会话（ 或限定项目目录）； 按 mtime 倒序
std::vector<SessionInfo> ListSessions(const std::wstring* projectCwd);

// 最近项目与审批配置（ %APPDATA%\pi Desktop\pi-desktop-config.json）
class RecentsStore {
public:
	explicit RecentsStore(const std::wstring& customFile = L"");
	// 返回 JSON 数组字符串 [{path,lastUsed}]
	std::string GetJson();
	// 工具审批模式： off | writes | all（ 与 recents 共用配置文件， 保留其他键）
	std::string GetApproval();
	void SetApproval(const std::string& mode);
	// 自定义 pi 可执行文件路径（ 空 = 自动从环境变量/PATH 查找）
	std::wstring GetPiPath();
	void SetPiPath(const std::wstring& path);
	void Touch(const std::wstring& path);
	// 从最近项目列表移除（ 不删除磁盘目录）， 有变化才落盘
	void Remove(const std::wstring& path);
	// 窗口尺寸/位置（ 正常状态矩形 + 是否最大化）
	bool GetWindowState(int& x, int& y, int& w, int& h, bool& maximized);
	void SetWindowState(int x, int y, int w, int h, bool maximized);

private:
	void Load();
	void Save();
	mutable std::mutex mtx_;
	std::wstring dir_;
	std::wstring file_;
	nlohmann::json doc_ = nlohmann::json::object();
	std::vector<std::pair<std::wstring, uint64_t>> recents_;
};