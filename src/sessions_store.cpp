#include "sessions_store.h"
#include "util.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>

using json = nlohmann::json;

namespace {

constexpr size_t SCAN_PREFIX_BYTES = 512 * 1024;
constexpr int MAX_DEPTH = 3;
constexpr size_t MAX_RECENTS = 10;

// UTF-8 安全截断（ 按码点计， 不切坏多字节序列）
std::string Utf8Truncate(const std::string& s, size_t maxChars) {
	size_t chars = 0;
	size_t i = 0;
	while (i < s.size() && chars < maxChars) {
		unsigned char c = (unsigned char)s[i];
		size_t len = 1;
		if ((c & 0x80) == 0) len = 1;
		else if ((c & 0xE0) == 0xC0) len = 2;
		else if ((c & 0xF0) == 0xE0) len = 3;
		else if ((c & 0xF8) == 0xF0) len = 4;
		i += len;
		chars++;
	}
	return s.substr(0, std::min(i, s.size()));
}

std::string CollapseWhitespace(std::string s) {
	std::string out;
	out.reserve(s.size());
	bool prevSpace = false;
	for (char ch : s) {
		bool isSpace = (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n');
		if (isSpace) {
			if (!prevSpace && !out.empty()) out.push_back(' ');
			prevSpace = true;
		} else {
			out.push_back(ch);
			prevSpace = false;
		}
	}
	while (!out.empty() && out.back() == ' ') out.pop_back();
	return out;
}

std::string ExtractUserText(const json& msg) {
	if (!msg.contains("content")) return {};
	const auto& content = msg["content"];
	if (content.is_string()) return content.get<std::string>();
	if (content.is_array()) {
		for (const auto& block : content) {
			if (!block.is_object()) continue;
			auto typeIt = block.find("type");
			if (typeIt == block.end() || !typeIt->is_string() || typeIt->get<std::string>() != "text") continue;
			auto textIt = block.find("text");
			if (textIt != block.end() && textIt->is_string()) return textIt->get<std::string>();
		}
	}
	return {};
}

// 解析单个会话文件前缀。
// 单行/单文件解析失败只影响该文件（跳过），不能放大成整个 sessions:list 报错；
// 摘要拿到后其余行先做子串预筛，只有可能是 session_info（改名记录）的行才进 JSON 解析，
// 未命名会话（大多数）不再逐行 parse 整个 512KB 前缀。
bool SummarizeSessionFile(const std::wstring& file, SessionInfo* out) {
	std::string raw = ReadFilePrefix(file, SCAN_PREFIX_BYTES);
	if (raw.empty()) return false;

	bool gotHeader = false;
	size_t start = 0;
	while (start < raw.size()) {
		size_t end = raw.find('\n', start);
		if (end == std::string::npos) end = raw.size();
		std::string line = raw.substr(start, end - start);
		if (!line.empty() && line.back() == '\r') line.pop_back();
		start = end + 1;
		if (line.empty()) continue;
		if (gotHeader && !out->snippet.empty()) {
			if (!out->name.empty()) break;
			if (line.find("\"session_info\"") == std::string::npos) continue;
		}
		try {
			json entry = json::parse(line, nullptr, false);
			if (entry.is_discarded() || !entry.is_object()) continue;
			auto typeIt = entry.find("type");
			std::string type = typeIt != entry.end() && typeIt->is_string() ? typeIt->get<std::string>() : "";
			if (type == "session") {
				gotHeader = true;
				auto idIt = entry.find("id");
				if (idIt != entry.end() && idIt->is_string()) out->id = idIt->get<std::string>();
				auto cwdIt = entry.find("cwd");
				if (cwdIt != entry.end() && cwdIt->is_string()) out->cwd = Utf8ToWide(cwdIt->get<std::string>());
			} else if (type == "session_info" && entry.contains("name") && entry["name"].is_string()) {
				out->name = entry["name"].get<std::string>();
			} else if (type == "message" && out->snippet.empty() && entry.contains("message")) {
				const json& msg = entry["message"];
				if (msg.is_object()) {
					auto roleIt = msg.find("role");
					if (roleIt != msg.end() && roleIt->is_string() && roleIt->get<std::string>() == "user") {
						std::string text = CollapseWhitespace(ExtractUserText(msg));
						if (!text.empty()) out->snippet = Utf8Truncate(text, 120);
					}
				}
			}
		} catch (...) {
			continue; // 单行字段类型异常：跳过该行，不影响整个列表
		}
		if (gotHeader && !out->name.empty() && !out->snippet.empty()) break;
	}
	if (!gotHeader) return false;
	out->file = file;
	out->mtime = FileMTimeMs(file);
	return true;
}

void WalkSessions(const std::wstring& dir, int depth, const std::wstring* projectCwd, std::vector<SessionInfo>* out) {
	WIN32_FIND_DATAW fd;
	HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
	if (h == INVALID_HANDLE_VALUE) return;
	do {
		std::wstring name = fd.cFileName;
		if (name == L"." || name == L"..") continue;
		std::wstring full = dir + L"\\" + name;
		if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
			if (depth < MAX_DEPTH) WalkSessions(full, depth + 1, projectCwd, out);
		} else if (name.size() > 6 && name.substr(name.size() - 6) == L".jsonl") {
			SessionInfo info;
			if (SummarizeSessionFile(full, &info)) {
				if (projectCwd && !PathEqualsInsensitive(info.cwd, *projectCwd)) continue;
				out->push_back(std::move(info));
			}
		}
	} while (FindNextFileW(h, &fd));
	FindClose(h);
}

uint64_t NowEpochMs() {
	return (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(
		std::chrono::system_clock::now().time_since_epoch()).count();
}

} // namespace

std::vector<SessionInfo> ListSessions(const std::wstring* projectCwd) {
	std::vector<SessionInfo> out;
	WalkSessions(PiSessionsRoot(), 0, projectCwd, &out);
	std::sort(out.begin(), out.end(), [](const SessionInfo& a, const SessionInfo& b) { return a.mtime > b.mtime; });
	return out;
}

RecentsStore::RecentsStore(const std::wstring& customFile) {
	if (!customFile.empty()) {
		file_ = customFile;
		const size_t sep = customFile.find_last_of(L"\\/");
		dir_ = (sep == std::wstring::npos) ? L"" : customFile.substr(0, sep);
		Load();
		return;
	}
	dir_ = AppDataDir();
	file_ = dir_ + L"\\pi-desktop-config.json";
	// 迁移早期版本的配置文件（ 旧名 pi-gui-config.json）
	std::wstring oldFile = dir_ + L"\\pi-gui-config.json";
	if (!FileExists(file_) && FileExists(oldFile)) {
		std::string raw = ReadFileAll(oldFile);
		if (!raw.empty()) {
			EnsureDir(dir_);
			if (WriteTextFile(file_, raw)) {
				DeleteFileW(oldFile.c_str()); // 迁移完成后移除旧文件
			}
		}
	}
	Load();
}

void RecentsStore::Load() {
	recents_.clear();
	doc_ = json::object();
	try {
		std::string raw = ReadFileAll(file_);
		if (raw.empty()) return;
		json parsed = json::parse(raw, nullptr, false);
		if (parsed.is_discarded() || !parsed.is_object()) return;
		doc_ = parsed;
		json doc = doc_;
		auto recentsIt = doc.find("recents");
		if (recentsIt == doc.end() || !recentsIt->is_array()) return;
		for (const auto& item : *recentsIt) {
			if (!item.is_object()) continue;
			auto pathIt = item.find("path");
			if (pathIt == item.end() || !pathIt->is_string()) continue;
			std::string path = pathIt->get<std::string>();
			if (path.empty()) continue;
			uint64_t lastUsed = 0;
			auto lastUsedIt = item.find("lastUsed");
			if (lastUsedIt != item.end() && lastUsedIt->is_number_unsigned()) lastUsed = lastUsedIt->get<uint64_t>();
			recents_.emplace_back(Utf8ToWide(path), lastUsed);
		}
	} catch (const std::exception& e) {
		// 配置字段类型异常时按"无最近项目"处理：本对象在静态初始化阶段构造，
		// 这里抛出异常会在 main 之前直接终止进程
		LogLine(std::string("recents load failed: ") + e.what());
		recents_.clear();
	} catch (...) {
		recents_.clear();
	}
}

void RecentsStore::Touch(const std::wstring& path) {
	std::lock_guard<std::mutex> lock(mtx_);
	std::wstring normalized = TrimTrailingSep(path);
	recents_.erase(std::remove_if(recents_.begin(), recents_.end(),
		[&](const auto& r) { return PathEqualsInsensitive(r.first, normalized); }), recents_.end());
	recents_.insert(recents_.begin(), { path, NowEpochMs() });
	if (recents_.size() > MAX_RECENTS) recents_.resize(MAX_RECENTS);
	Save();
}

void RecentsStore::Remove(const std::wstring& path) {
	std::lock_guard<std::mutex> lock(mtx_);
	std::wstring normalized = TrimTrailingSep(path);
	size_t before = recents_.size();
	recents_.erase(std::remove_if(recents_.begin(), recents_.end(),
		[&](const auto& r) { return PathEqualsInsensitive(r.first, normalized); }), recents_.end());
	if (recents_.size() != before) Save();
}

bool RecentsStore::GetWindowState(int& x, int& y, int& w, int& h, bool& maximized) {
	std::lock_guard<std::mutex> lock(mtx_);
	if (!doc_.is_object() || !doc_.contains("window") || !doc_["window"].is_object()) return false;
	const json& win = doc_["window"];
	auto num = [&](const char* key) -> bool {
		return win.contains(key) && win[key].is_number_integer();
	};
	if (!num("x") || !num("y") || !num("w") || !num("h")) return false;
	x = win["x"].get<int>();
	y = win["y"].get<int>();
	w = win["w"].get<int>();
	h = win["h"].get<int>();
	maximized = win.contains("maximized") && win["maximized"].is_boolean() && win["maximized"].get<bool>();
	return w > 0 && h > 0;
}

void RecentsStore::SetWindowState(int x, int y, int w, int h, bool maximized) {
	std::lock_guard<std::mutex> lock(mtx_);
	if (!doc_.is_object()) doc_ = json::object();
	doc_["window"] = { {"x", x}, {"y", y}, {"w", w}, {"h", h}, {"maximized", maximized} };
	Save();
}

void RecentsStore::Save() {
	json doc = doc_.is_object() ? doc_ : json::object();
	doc["recents"] = json::array();
	for (const auto& [path, lastUsed] : recents_) {
		doc["recents"].push_back({ {"path", WideToUtf8(path)}, {"lastUsed", lastUsed} });
	}
	if (!dir_.empty()) EnsureDir(dir_);
	WriteTextFile(file_, doc.dump(2));
}

std::string RecentsStore::GetApproval() {
	std::lock_guard<std::mutex> lock(mtx_);
	std::string m = (doc_.is_object() && doc_.contains("approval") && doc_["approval"].is_string())
		? doc_["approval"].get<std::string>() : "off";
	return (m == "writes" || m == "all") ? m : "off";
}

void RecentsStore::SetApproval(const std::string& mode) {
	std::lock_guard<std::mutex> lock(mtx_);
	if (!doc_.is_object()) doc_ = json::object();
	doc_["approval"] = (mode == "writes" || mode == "all") ? mode : "off";
	Save();
}

std::wstring RecentsStore::GetPiPath() {
	std::lock_guard<std::mutex> lock(mtx_);
	if (!doc_.is_object() || !doc_.contains("piPath") || !doc_["piPath"].is_string()) return {};
	return Utf8ToWide(doc_["piPath"].get<std::string>());
}

void RecentsStore::SetPiPath(const std::wstring& path) {
	std::lock_guard<std::mutex> lock(mtx_);
	if (!doc_.is_object()) doc_ = json::object();
	if (path.empty()) doc_.erase("piPath");
	else doc_["piPath"] = WideToUtf8(path);
	Save();
}

std::string RecentsStore::GetJson() {
	std::lock_guard<std::mutex> lock(mtx_);
	json arr = json::array();
	for (const auto& [path, lastUsed] : recents_) {
		arr.push_back({ {"path", WideToUtf8(path)}, {"lastUsed", lastUsed} });
	}
	return arr.dump();
}