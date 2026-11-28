#include "bridge.h"
#include "bridge_contract.h"
#include "file_tree.h"
#include "git_util.h"
#include "util.h"

#include <nlohmann/json.hpp>
#include <exception>
#include <algorithm>
#include <cwchar>
#include <functional>
#include <map>
#include <vector>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wrl.h>

using json = nlohmann::json;
using Microsoft::WRL::ComPtr;

namespace {

// 安全取字符串： 缺失 / null / 非字符串都返回默认值（ nlohmann value() 会对 null 抛异常）
std::string JsonStr(const json& obj, const char* key, const std::string& def = "") {
	auto it = obj.find(key);
	if (it == obj.end() || it->is_null() || !it->is_string()) return def;
	return it->get<std::string>();
}

// ---- @ 文件提及：项目内文件扫描（有界深度/数量，跳过依赖与构建目录） ----
bool SkipProjectDirName(const std::wstring& name) {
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

void WalkProjectFiles(const std::wstring& dir, const std::wstring& rel, int depth, std::vector<std::wstring>& out) {
	constexpr int kMaxDepth = 8;
	constexpr size_t kMaxFiles = 3000;
	if (depth > kMaxDepth || out.size() >= kMaxFiles) return;
	WIN32_FIND_DATAW fd{};
	HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
	if (h == INVALID_HANDLE_VALUE) return;
	std::vector<std::wstring> subdirs;
	do {
		std::wstring name = fd.cFileName;
		if (name == L"." || name == L"..") continue;
		if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
		if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
			if (!SkipProjectDirName(name)) subdirs.push_back(name);
		} else {
			out.push_back(rel.empty() ? name : rel + L"\\" + name);
			if (out.size() >= kMaxFiles) break;
		}
	} while (FindNextFileW(h, &fd));
	FindClose(h);
	for (const auto& d : subdirs) {
		if (out.size() >= kMaxFiles) break;
		WalkProjectFiles(dir + L"\\" + d, rel.empty() ? d : rel + L"\\" + d, depth + 1, out);
	}
}

std::vector<std::wstring> ListProjectFiles(const std::wstring& root) {
	std::vector<std::wstring> out;
	std::wstring base = TrimTrailingSep(root);
	if (base.empty() || !DirExists(base)) return out;
	WalkProjectFiles(base, L"", 0, out);
	std::sort(out.begin(), out.end(), [](const std::wstring& a, const std::wstring& b) {
		return _wcsicmp(a.c_str(), b.c_str()) < 0;
	});
	return out;
}

// 多选图片对话框（UI 线程仅取路径，读盘与 Base64 编码丢给后台线程）
std::vector<std::wstring> PickImagePaths(HWND owner) {
	std::vector<std::wstring> paths;
	ComPtr<IFileOpenDialog> dlg;
	if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) return paths;
	DWORD opts = 0;
	dlg->GetOptions(&opts);
	dlg->SetOptions(opts | FOS_ALLOWMULTISELECT | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
	COMDLG_FILTERSPEC filters[] = { {L"Images", L"*.png;*.jpg;*.jpeg;*.webp;*.gif"} };
	dlg->SetFileTypes(1, filters);
	dlg->SetTitle(L"选择图片");
	if (FAILED(dlg->Show(owner))) return paths;

	ComPtr<IShellItemArray> items;
	if (FAILED(dlg->GetResults(&items))) return paths;
	DWORD count = 0;
	items->GetCount(&count);
	for (DWORD i = 0; i < count; i++) {
		ComPtr<IShellItem> item;
		if (FAILED(items->GetItemAt(i, &item))) continue;
		PWSTR path = nullptr;
		if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) || !path) continue;
		paths.emplace_back(path);
		CoTaskMemFree(path);
	}
	return paths;
}

nlohmann::json EncodePickedImages(const std::vector<std::wstring>& paths) {
	nlohmann::json out = nlohmann::json::array();
	for (const auto& wpath : paths) {
		std::string raw = ReadFileAll(wpath);
		if (raw.empty() || raw.size() > 5 * 1024 * 1024) continue;
		std::wstring lower = ToLowerW(wpath);
		std::string mime = "image/jpeg";
		if (lower.size() > 4 && lower.substr(lower.size() - 4) == L".png") mime = "image/png";
		else if (lower.size() > 5 && lower.substr(lower.size() - 5) == L".webp") mime = "image/webp";
		else if (lower.size() > 4 && lower.substr(lower.size() - 4) == L".gif") mime = "image/gif";

		size_t slash = wpath.find_last_of(L"\\/");
		std::wstring name = slash == std::wstring::npos ? wpath : wpath.substr(slash + 1);
		out.push_back({ {"name", WideToUtf8(name)}, {"mime", mime}, {"data", Base64Encode(raw)} });
	}
	return out;
}

std::wstring PickPiExecutable(HWND owner) {
	ComPtr<IFileOpenDialog> dlg;
	if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) return {};
	DWORD opts = 0;
	dlg->GetOptions(&opts);
	dlg->SetOptions(opts | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
	COMDLG_FILTERSPEC filters[] = { { L"pi 可执行文件", L"*.exe;*.cmd" }, { L"所有文件", L"*.*" } };
	dlg->SetFileTypes(2, filters);
	dlg->SetTitle(L"选择 pi 可执行文件（pi.exe 或 pi.cmd）");
	if (FAILED(dlg->Show(owner))) return {};
	ComPtr<IShellItem> item;
	if (FAILED(dlg->GetResult(&item))) return {};
	PWSTR path = nullptr;
	if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) || !path) return {};
	std::wstring out(path);
	CoTaskMemFree(path);
	return out;
}

// 选择文件夹（ IFileOpenDialog）
std::wstring PickFolder(HWND owner) {
	ComPtr<IFileOpenDialog> dlg;
	if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) return {};
	DWORD opts = 0;
	dlg->GetOptions(&opts);
	dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
	dlg->SetTitle(L"选择项目文件夹（ pi 将在此目录运行）");
	if (FAILED(dlg->Show(owner))) return {};
	ComPtr<IShellItem> item;
	if (FAILED(dlg->GetResult(&item))) return {};
	PWSTR path = nullptr;
	if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) || !path) return {};
	std::wstring out(path);
	CoTaskMemFree(path);
	return out;
}

std::wstring PickExportPath(HWND owner, const std::wstring& defaultName) {
	ComPtr<IFileSaveDialog> dlg;
	if (FAILED(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) return {};
	COMDLG_FILTERSPEC filters[] = { { L"HTML 文件", L"*.html" }, { L"所有文件", L"*.*" } };
	dlg->SetFileTypes(2, filters);
	dlg->SetDefaultExtension(L"html");
	dlg->SetTitle(L"导出会话为 HTML");
	std::wstring name = TrimTrailingSep(defaultName);
	if (name.empty()) name = L"pi-session";
	for (auto& c : name) {
		if (wcschr(L"<>:\"/\\|?*", c)) c = L'-';
	}
	if (name.size() < 5 || _wcsicmp(name.c_str() + name.size() - 5, L".html") != 0) name += L".html";
	dlg->SetFileName(name.c_str());
	DWORD opts = 0;
	dlg->GetOptions(&opts);
	dlg->SetOptions(opts | FOS_FORCEFILESYSTEM | FOS_OVERWRITEPROMPT | FOS_PATHMUSTEXIST);
	if (FAILED(dlg->Show(owner))) return {};
	ComPtr<IShellItem> item;
	if (FAILED(dlg->GetResult(&item))) return {};
	PWSTR path = nullptr;
	if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) || !path) return {};
	std::wstring out(path);
	CoTaskMemFree(path);
	return out;
}

json MakeReply(const json& jsId, bool ok, const json& data, const std::string& error) {
	json reply;
	reply["id"] = jsId;
	reply["ok"] = ok;
	if (ok) reply["data"] = data;
	else reply["error"] = error;
	return reply;
}

void Reply(AppState& app, const json& jsId, bool ok, const json& data, const std::string& error) {
	PostJsonToWeb(app, MakeReply(jsId, ok, data, error).dump());
}

// 组装会话列表 JSON（ 与 Electron 版字段一致）
json SessionsToJson(const std::vector<SessionInfo>& list) {
	json arr = json::array();
	for (const auto& s : list) {
		json item;
		item["file"] = WideToUtf8(s.file);
		item["cwd"] = WideToUtf8(s.cwd);
		item["id"] = s.id;
		item["name"] = s.name.empty() ? json(nullptr) : json(s.name);
		item["snippet"] = s.snippet;
		item["mtime"] = s.mtime;
		arr.push_back(std::move(item));
	}
	return arr;
}

// ============================================================================
// 跨线程投递
// 所有从工作线程/读取线程往 UI 线程送字符串的路径都走这里：
// 失败（窗口已销毁、消息队列满）时必须自己回收，否则每次泄漏一段 payload。
// ============================================================================

void PostOwnedString(HWND hwnd, UINT msg, std::string&& payload) {
	auto* raw = new std::string(std::move(payload));
	if (!PostMessageW(hwnd, msg, 0, (LPARAM)raw)) delete raw;
}

void PostPiEvent(HWND hwnd, json& ev) {
	PostOwnedString(hwnd, WM_APP_PI_EVENT, ev.dump());
}

// pi 版本缓存：探测要 spawn 进程（最长 3 秒），只在后台线程写。
// 用 mutex + 代际号避免用户切换 pi 路径期间被旧探测结果写回覆盖。
std::mutex g_piVersionMtx;
std::string g_piVersionCached;
uint64_t g_piVersionGen = 0;

std::pair<std::string, uint64_t> CachedPiVersionSnap() {
	std::lock_guard<std::mutex> lock(g_piVersionMtx);
	return { g_piVersionCached, g_piVersionGen };
}

void InvalidateCachedPiVersion() {
	std::lock_guard<std::mutex> lock(g_piVersionMtx);
	g_piVersionCached.clear();
	++g_piVersionGen;
}

void SetCachedPiVersionIfGen(uint64_t expectedGen, const std::string& v) {
	std::lock_guard<std::mutex> lock(g_piVersionMtx);
	if (g_piVersionGen == expectedGen) g_piVersionCached = v;
}
// ---- sessions:list 后台扫描 ----
// ListSessions 要读所有会话文件的前缀（可能上百毫秒到数秒），放在工作线程做；
// 扫描期间新到的请求攒成一批，一次扫描服务所有等待者；应答经 WM_APP_BRIDGE_REPLY 回投。
void SessionsWorkerLoop(AppState* app) {
	HWND hwnd = app->hwnd;
	std::vector<std::pair<json, std::wstring>> batch;
	for (;;) {
		{
			std::unique_lock<std::mutex> lock(app->sessionsMtx_);
			app->sessionsCv_.wait(lock, [app] { return app->sessionsShutdown_ || !app->sessionsPending_.empty(); });
			if (app->sessionsShutdown_) return;
			// 取走本批后必须清空 batch 的旧内容：swap 会把上一轮处理过的请求
			// 换回 pending_ 里，谓词恒真 → worker 永久空转、重复应答、重复扫描。
			batch.clear();
			batch.swap(app->sessionsPending_);
		}
		// 整个处理块兜异常：ListSessions / dump() / PostOwnedString 任一抛出
		// 且逃出工作线程就是 std::terminate（整个宿主消失）。
		try {
			const auto all = ListSessions(nullptr);
			std::vector<std::string> payloads;
			for (const auto& [jsId, projectCwd] : batch) {
				json data;
				if (projectCwd.empty()) {
					data = SessionsToJson(all);
				} else {
					std::vector<SessionInfo> filtered;
					for (const auto& s : all) {
						if (PathEqualsInsensitive(s.cwd, projectCwd)) filtered.push_back(s);
					}
					data = SessionsToJson(filtered);
				}
				payloads.push_back(MakeReply(jsId, true, data, "").dump());
			}
			for (auto& payload : payloads) {
				PostOwnedString(hwnd, WM_APP_BRIDGE_REPLY, std::move(payload));
			}
		} catch (const std::exception& e) {
			LogLine(std::string("sessions worker: batch failed: ") + e.what());
		} catch (...) {
			LogLine("sessions worker: batch failed (unknown)");
		}
	}
}

// ---- git 后台任务 ----
// 与 sessions 扫描并列但独立：diff 请求不应排在一堆会话文件扫描后面。
// 每个任务自带 cwd 副本，工作线程不读 AppState 的可变字段。
void GitWorkerLoop(AppState* app) {
	HWND hwnd = app->hwnd;
	std::vector<GitJob> batch;
	for (;;) {
		{
			std::unique_lock<std::mutex> lock(app->gitMtx_);
			app->gitCv_.wait(lock, [app] { return app->gitShutdown_ || !app->gitPending_.empty(); });
			if (app->gitShutdown_) return;
			// 同 sessions worker：swap 前先清空，否则上一轮的 batch 被换回队列，
			// 谓词恒真 → 无限重新执行 git 子进程并重复应答。
			batch.clear();
			batch.swap(app->gitPending_);
		}
		for (const auto& job : batch) {
			json data;
			std::string error;
			try {
				if (job.method == "app:pi-version") {
					// 前端是 fire-and-forget 调的，这里算完再回，UI 线程全程不阻塞
					const uint64_t gen = CachedPiVersionSnap().second;
					const std::wstring piPath = ResolvePiPath(app->recents.GetPiPath());
					data = GetPiVersion(piPath);
					SetCachedPiVersionIfGen(gen, data.get<std::string>());
				} else if (job.method == "git:status") {
					const std::string root = GitRepoRoot(job.cwd);
					if (root.empty()) {
						// 区分两种情况：git 没装/跑不起来 vs 目录确实不是仓库。
						// 都报"不是仓库"会把用户引向错误方向。
						data["isRepo"] = false;
						data["gitAvailable"] = GitAvailable(job.cwd);
						if (!data["gitAvailable"].get<bool>()) {
							data["error"] = "找不到可执行的 git。请确认 git 已安装且在 PATH 中。";
						}
					} else {
						data["isRepo"] = true;
						data["root"] = root;
						data["branch"] = GitCurrentBranch(job.cwd);
						json files = json::array();
						for (const auto& f : GitStatus(job.cwd)) {
							json item;
							item["path"] = f.path;
							if (!f.origPath.empty()) item["origPath"] = f.origPath;
							item["status"] = f.status;
							item["staged"] = f.staged;
							item["worktree"] = f.worktree;
							files.push_back(std::move(item));
						}
						data["files"] = std::move(files);
					}
				} else if (job.method == "git:diff") {
					const GitDiffResult dr = GitDiff(job.cwd, job.path, job.staged);
					json blocks = json::array();
					for (const auto& b : dr.blocks) {
						json item;
						item["path"] = b.path;
						item["header"] = b.header;
						item["body"] = b.body;
						item["plus"] = b.plus;
						item["minus"] = b.minus;
						item["binary"] = b.binary;
						blocks.push_back(std::move(item));
					}
					data["blocks"] = std::move(blocks);
					// 输出超上限被截断时明确告知，避免前端把残缺 diff 当完整展示
					if (dr.truncated) data["truncated"] = true;
				} else if (job.method == "git:discard") {
					error = GitDiscard(job.cwd, job.path, job.staged, job.origPath);
				} else if (job.method == "files:list") {
					json arr = json::array();
					for (const auto& f : ListProjectFiles(job.cwd)) {
						std::string rel = WideToUtf8(f);
						for (auto& c : rel) {
							if (c == '\\') c = '/';
						}
						arr.push_back(std::move(rel));
					}
					data = std::move(arr);
				} else if (job.method == "files:tree") {
					// 先取 git 状态做成 map，再把树标记上；非 git 仓库时 map 为空，
					// 树照常返回（文件列表本身不依赖 git）
					//
					// 路径基准对齐：GitStatus 的 path 是「仓库根相对」，
					// 而 BuildFileTree 的 relPath 是「job.cwd 相对」。
					// 项目目录是仓库子目录时必须换算，否则所有徽标都 miss。
					std::map<std::string, std::string> statusMap;
					bool isRepo = false;
					const std::string repoRoot = GitRepoRoot(job.cwd);
					if (!repoRoot.empty()) {
						isRepo = true;
						const std::string cwdSlash = WideToUtf8(TrimTrailingSep(job.cwd));
						// 把 cwd 换算成相对仓库根的前缀（POSIX 分隔符、末尾带 /）
						const std::string cwdRel = RelativeToRepoRoot(repoRoot, cwdSlash);
						for (const auto& f : GitStatus(job.cwd)) {
							// 只保留落在项目目录内的条目，并把 key 改成相对 cwd
							std::string key = f.path;
							if (!cwdRel.empty()) {
								if (key.rfind(cwdRel + "/", 0) != 0) continue;
								key = key.substr(cwdRel.size() + 1);
							}
							statusMap[key] = f.status;
						}
					}
					int maxDepth = 4;
					try { maxDepth = std::stoi(job.path); } catch (...) { /* 用默认值 */ }
					auto tree = BuildFileTree(job.cwd, maxDepth, statusMap, job.origPath);
					json nodes = json::array();
					std::function<void(const std::vector<FileTreeNode>&, json&)> emit =
						[&](const std::vector<FileTreeNode>& list, json& out) {
							for (const auto& n : list) {
								json item;
								item["name"] = n.name;
								item["path"] = n.relPath;
								item["dir"] = n.isDir;
								if (!n.gitStatus.empty()) item["git"] = n.gitStatus;
								if (n.truncated) item["truncated"] = true;
								if (n.isDir && !n.children.empty()) {
									json kids = json::array();
									emit(n.children, kids);
									item["children"] = std::move(kids);
								}
								out.push_back(std::move(item));
							}
						};
					emit(tree, nodes);
					data["isRepo"] = isRepo;
					data["root"] = WideToUtf8(TrimTrailingSep(job.cwd));
					if (!job.origPath.empty()) data["relDir"] = job.origPath;
					data["nodes"] = std::move(nodes);
				} else if (job.method == "files:read") {
					std::wstring full;
					if (!ResolveSafeChildPath(job.cwd, job.path, full, error)) {
						// error 已由 ResolveSafeChildPath 填充
					} else if (!FileExists(full)) {
						error = "文件不存在或不是普通文件";
					} else {
						constexpr size_t kMaxPreviewBytes = 512 * 1024;
						std::string raw = ReadFilePrefix(full, kMaxPreviewBytes + 1);
						bool truncated = raw.size() > kMaxPreviewBytes;
						if (truncated) raw.resize(kMaxPreviewBytes);
						bool binary = IsBinaryBytes(raw);
						data["path"] = job.path;
						data["binary"] = binary;
						data["truncated"] = truncated;
						data["content"] = binary ? std::string("") : ToValidUtf8(raw);
					}
				} else {
					error = "未知 git 方法: " + job.method;
				}
			} catch (const std::exception& e) {
				error = std::string("git 操作异常: ") + e.what();
			} catch (...) {
				error = "git 操作未知异常";
			}
			// dump()/PostOwnedString 也在 try 之外的话，非法 UTF-8 或 bad_alloc
			// 会逃出工作线程 → std::terminate。整条应答构造一起兜住。
			try {
				PostOwnedString(hwnd, WM_APP_BRIDGE_REPLY, MakeReply(job.jsId, error.empty(), error.empty() ? data : json(nullptr), error).dump());
			} catch (const std::exception& e) {
				LogLine(std::string("git worker: reply dump failed: ") + e.what());
			} catch (...) {
				LogLine("git worker: reply dump failed (unknown)");
			}
		}
	}
}

// ---- 生命周期与重 I/O 后台任务（避免在 UI 线程同步阻塞） ----
void LifecycleWorkerLoop(AppState* app) {
	HWND hwnd = app->hwnd;
	std::vector<LifecycleJob> batch;
	for (;;) {
		{
			std::unique_lock<std::mutex> lock(app->lifecycleMtx_);
			app->lifecycleCv_.wait(lock, [app] { return app->lifecycleShutdown_ || !app->lifecyclePending_.empty(); });
			if (app->lifecycleShutdown_) return;
			batch.clear();
			batch.swap(app->lifecyclePending_);
		}
		auto isSuperseded = [&](size_t idx, const std::string& m) -> bool {
			const bool isSession = (m == "session:start" || m == "session:stop");
			const bool isWatch = (m == "files:watch");
			if (!isSession && !isWatch) return false;
			auto matchesSameGroup = [&](const LifecycleJob& other) {
				return isSession ? (other.method == "session:start" || other.method == "session:stop")
					: (other.method == "files:watch");
			};
			for (size_t j = idx + 1; j < batch.size(); ++j) {
				if (matchesSameGroup(batch[j])) return true;
			}
			std::lock_guard<std::mutex> lock(app->lifecycleMtx_);
			for (const auto& q : app->lifecyclePending_) {
				if (matchesSameGroup(q)) return true;
			}
			return false;
		};
		for (size_t i = 0; i < batch.size(); ++i) {
			const auto& job = batch[i];
			json data;
			std::string error;
			try {
				if (isSuperseded(i, job.method)) {
					error = "已被更新的请求取代";
				} else if (job.method == "session:start") {
					app->session.stop();
					app->sessionActive = false;

					std::vector<std::wstring> extra;
					if (!job.sessionPath.empty()) {
						extra.push_back(L"--session");
						extra.push_back(job.sessionPath);
					} else {
						extra.push_back(L"--continue");
					}
					std::vector<std::pair<std::wstring, std::wstring>> extraEnv;
					if (job.approval != "off") {
						if (FileExists(job.extPath)) {
							extra.push_back(L"--extension");
							extra.push_back(job.extPath);
						}
						extraEnv.emplace_back(L"PI_DESKTOP_APPROVAL", Utf8ToWide(job.approval));
					}
					std::string err;
					bool ok = app->session.start(job.piPath, job.cwd, extra,
						[hwnd](const std::string& rawLine) {
							json ev;
							ev["kind"] = "event";
							json rec = json::parse(rawLine, nullptr, false);
							ev["payload"] = rec.is_discarded() ? json(nullptr) : rec;
							PostPiEvent(hwnd, ev);
						},
						[hwnd](int code, const std::string& stderrTail) {
							json ev;
							ev["kind"] = "exit";
							ev["payload"]["code"] = code;
							ev["payload"]["signal"] = nullptr;
							ev["payload"]["stderrTail"] = stderrTail;
							PostPiEvent(hwnd, ev);
						},
						&err, extraEnv);
					if (!ok) {
						json ev;
						ev["kind"] = "spawn-error";
						ev["payload"]["message"] = err;
						PostPiEvent(hwnd, ev);
						error = err.empty() ? "启动 pi 失败" : err;
					} else {
						app->sessionActive = true;
						data = { {"piPath", WideToUtf8(job.piPath)} };
					}
				} else if (job.method == "session:stop") {
					app->session.stop();
					app->sessionActive = false;
					data = true;
				} else if (job.method == "files:watch") {
					if (!job.watchOn) {
						app->watcher.stop();
						data = false;
					} else {
						data = app->watcher.start(job.cwd, [hwnd]() {
							json ev;
							ev["kind"] = "files-changed";
							ev["payload"]["root"] = "";
							PostPiEvent(hwnd, ev);
						});
					}
				} else if (job.method == "dialog:pick-images") {
					data = EncodePickedImages(job.imagePaths);
				} else {
					error = "未知生命周期方法: " + job.method;
				}
			} catch (const std::exception& e) {
				error = std::string("后台任务异常: ") + e.what();
			} catch (...) {
				error = "后台任务未知异常";
			}
			try {
				PostOwnedString(hwnd, WM_APP_BRIDGE_REPLY,
					MakeReply(job.jsId, error.empty(), error.empty() ? data : json(nullptr), error).dump());
			} catch (const std::exception& e) {
				LogLine(std::string("lifecycle worker: reply dump failed: ") + e.what());
			} catch (...) {
				LogLine("lifecycle worker: reply dump failed (unknown)");
			}
		}
	}
}

} // namespace

void AppState::EnsureSessionsWorker() {
	std::lock_guard<std::mutex> lock(sessionsMtx_);
	if (!sessionsWorker_.joinable()) sessionsWorker_ = std::thread(SessionsWorkerLoop, this);
}

void AppState::StopSessionsWorker() {
	{
		std::lock_guard<std::mutex> lock(sessionsMtx_);
		sessionsShutdown_ = true;
	}
	sessionsCv_.notify_all();
	if (sessionsWorker_.joinable()) sessionsWorker_.join();
}

void AppState::EnsureGitWorker() {
	std::lock_guard<std::mutex> lock(gitMtx_);
	if (!gitWorker_.joinable()) gitWorker_ = std::thread(GitWorkerLoop, this);
}

void AppState::StopGitWorker() {
	{
		std::lock_guard<std::mutex> lock(gitMtx_);
		gitShutdown_ = true;
	}
	gitCv_.notify_all();
	if (gitWorker_.joinable()) gitWorker_.join();
}

void AppState::EnsureLifecycleWorker() {
	std::lock_guard<std::mutex> lock(lifecycleMtx_);
	if (!lifecycleWorker_.joinable()) lifecycleWorker_ = std::thread(LifecycleWorkerLoop, this);
}

void AppState::StopLifecycleWorker() {
	{
		std::lock_guard<std::mutex> lock(lifecycleMtx_);
		lifecycleShutdown_ = true;
	}
	lifecycleCv_.notify_all();
	if (lifecycleWorker_.joinable()) lifecycleWorker_.join();
}

void PostJsonToWeb(AppState& app, const std::string& jsonStr) {
	PostJsonToWeb(app, Utf8ToWide(jsonStr));
}

void PostJsonToWeb(AppState& app, const std::wstring& jsonStr) {
	if (app.webview) {
		app.webview->PostWebMessageAsJson(jsonStr.c_str());
	}
}

void BridgeHandleMessage(AppState& app, const std::string& messageJson) {
	json msg = json::parse(messageJson, nullptr, false);
	if (msg.is_discarded() || !msg.is_object()) return;
	json jsId = msg.contains("id") ? msg["id"] : json(nullptr);
	std::string method = JsonStr(msg, "method");
	if (method.empty()) return;
	json params = msg.contains("params") && msg["params"].is_object() ? msg["params"] : json::object();

	std::string contractError;
	if (!ipc::Validate(method, params, contractError)) {
		LogLine("bridge reject: " + contractError + " method=" + method);
		Reply(app, jsId, false, nullptr, contractError);
		return;
	}

	LogLine("bridge: " + method);
	try {

	if (method == "session:start") {
		std::wstring cwd = Utf8ToWide(JsonStr(params, "cwd"));
		std::wstring sessionPath = Utf8ToWide(JsonStr(params, "sessionPath"));
		app.sessionActive = false;
		app.sessionCwd = cwd;
		app.sessionPath = sessionPath;

		LifecycleJob job;
		job.jsId = jsId;
		job.method = "session:start";
		job.cwd = std::move(cwd);
		job.sessionPath = std::move(sessionPath);
		job.piPath = ResolvePiPath(app.recents.GetPiPath());
		job.approval = app.recents.GetApproval();
		job.extPath = ResourcesDir() + L"\\pi-approval-extension.js";
		app.EnsureLifecycleWorker();
		{
			std::lock_guard<std::mutex> lock(app.lifecycleMtx_);
			app.lifecyclePending_.push_back(std::move(job));
		}
		app.lifecycleCv_.notify_all();
		return;
	}

	if (method == "session:stop") {
		app.sessionActive = false;
		LifecycleJob job;
		job.jsId = jsId;
		job.method = "session:stop";
		app.EnsureLifecycleWorker();
		{
			std::lock_guard<std::mutex> lock(app.lifecycleMtx_);
			app.lifecyclePending_.push_back(std::move(job));
		}
		app.lifecycleCv_.notify_all();
		return;
	}

	if (method == "session:info") {
		if (!app.sessionActive) {
			Reply(app, jsId, true, nullptr, "");
			return;
		}
		json info;
		info["cwd"] = WideToUtf8(app.sessionCwd);
		info["sessionPath"] = app.sessionPath.empty() ? json(nullptr) : json(WideToUtf8(app.sessionPath));
		Reply(app, jsId, true, info, "");
		return;
	}

	if (method == "pi:command") {
		int timeoutMs = 0;
		auto timeoutIt = params.find("timeoutMs");
		if (timeoutIt != params.end() && timeoutIt->is_number_integer()) {
			timeoutMs = timeoutIt->get<int>();
		}
		if (timeoutMs < 0) timeoutMs = 0;
		if (timeoutMs > 120000) timeoutMs = 120000;
		json cmd = params;
		cmd.erase("timeoutMs");
		std::string cmdJson = cmd.dump();
		HWND hwnd = app.hwnd;
		app.session.request(cmdJson, [hwnd, jsId](bool ok, const std::string& responseJson, const std::string& error) {
			json reply;
			reply["id"] = jsId;
			reply["ok"] = ok;
			if (ok) {
				json rec = json::parse(responseJson, nullptr, false);
				reply["data"] = rec.is_discarded() ? json(nullptr) : rec;
			} else {
				reply["error"] = error;
			}
			PostOwnedString(hwnd, WM_APP_BRIDGE_REPLY, reply.dump());
		}, timeoutMs);
		return;
	}

	if (method == "pi:send-raw") {
		if (params.contains("record")) app.session.sendRaw(params["record"].dump());
		Reply(app, jsId, true, true, "");
		return;
	}

	if (method == "dialog:pick-folder") {
		// 这里不写最近列表：是否加入由渲染层判断（只有新目录才写入，已存在的保持原顺序）
		std::wstring folder = PickFolder(app.hwnd);
		if (folder.empty()) {
			Reply(app, jsId, true, nullptr, "");
			return;
		}
		Reply(app, jsId, true, WideToUtf8(folder), "");
		return;
	}

	if (method == "config:get-approval") {
		Reply(app, jsId, true, app.recents.GetApproval(), "");
		return;
	}

	if (method == "config:set-approval") {
		std::string mode = JsonStr(params, "mode");
		if (mode != "off" && mode != "writes" && mode != "all") {
			Reply(app, jsId, false, nullptr, "无效的审批模式: " + mode);
			return;
		}
		app.recents.SetApproval(mode);
		Reply(app, jsId, true, true, "");
		return;
	}

	if (method == "config:get-pi-path") {
		Reply(app, jsId, true, WideToUtf8(app.recents.GetPiPath()), "");
		return;
	}

	if (method == "config:set-pi-path") {
		std::wstring wpath = Utf8ToWide(JsonStr(params, "path"));
		if (!wpath.empty() && !FileExists(wpath)) {
			Reply(app, jsId, false, nullptr, "指定的可执行文件不存在");
			return;
		}
		app.recents.SetPiPath(wpath);
		InvalidateCachedPiVersion();
		Reply(app, jsId, true, WideToUtf8(ResolvePiPath(wpath)), "");
		return;
	}

	if (method == "dialog:pick-pi") {
		std::wstring path = PickPiExecutable(app.hwnd);
		Reply(app, jsId, true, path.empty() ? json(nullptr) : json(WideToUtf8(path)), "");
		return;
	}

	if (method == "dialog:pick-images") {
		auto paths = PickImagePaths(app.hwnd);
		if (paths.empty()) {
			Reply(app, jsId, true, json::array(), "");
			return;
		}
		LifecycleJob job;
		job.jsId = jsId;
		job.method = "dialog:pick-images";
		job.imagePaths = std::move(paths);
		app.EnsureLifecycleWorker();
		{
			std::lock_guard<std::mutex> lock(app.lifecycleMtx_);
			app.lifecyclePending_.push_back(std::move(job));
		}
		app.lifecycleCv_.notify_all();
		return;
	}

	if (method == "dialog:pick-export") {
		std::wstring path = PickExportPath(app.hwnd, Utf8ToWide(JsonStr(params, "defaultName")));
		Reply(app, jsId, true, path.empty() ? json(nullptr) : json(WideToUtf8(path)), "");
		return;
	}

	if (method == "sessions:list") {
		std::wstring projectCwd;
		if (params.contains("projectCwd") && params["projectCwd"].is_string()) {
			projectCwd = Utf8ToWide(params["projectCwd"].get<std::string>());
		}
		// 扫描耗时与磁盘上的会话总量成正比，放后台线程，应答由工作线程经 WM_APP_BRIDGE_REPLY 回投
		app.EnsureSessionsWorker();
		{
			std::lock_guard<std::mutex> lock(app.sessionsMtx_);
			app.sessionsPending_.emplace_back(jsId, projectCwd);
		}
		app.sessionsCv_.notify_all();
		return;
	}

	if (method == "sessions:delete") {
		std::wstring file = Utf8ToWide(JsonStr(params, "file"));
		if (file.empty()) { Reply(app, jsId, false, nullptr, "缺少会话路径"); return; }
		std::wstring full(32768, L'\0');
		DWORD n = GetFullPathNameW(file.c_str(), (DWORD)full.size(), full.data(), nullptr);
		if (n == 0 || n >= full.size()) { Reply(app, jsId, false, nullptr, "无效的会话路径"); return; }
		full.resize(n);
		// 只允许删除会话根目录下的 .jsonl 文件
		std::wstring root = TrimTrailingSep(PiSessionsRoot());
		bool inside = full.size() > root.size() + 1 &&
			_wcsnicmp(full.c_str(), root.c_str(), root.size()) == 0 && full[root.size()] == L'\\';
		bool isJsonl = full.size() > 6 && _wcsicmp(full.c_str() + full.size() - 6, L".jsonl") == 0;
		if (!inside || !isJsonl) { Reply(app, jsId, false, nullptr, "无效的会话路径"); return; }
		if (!FileExists(full)) { Reply(app, jsId, false, nullptr, "会话文件不存在"); return; }
		if (!DeleteFileW(full.c_str())) { Reply(app, jsId, false, nullptr, "删除失败（文件可能被占用）"); return; }
		Reply(app, jsId, true, true, "");
		return;
	}

	if (method == "git:status" || method == "git:diff" || method == "git:discard") {
		// git 调用可能耗时数百毫秒到数秒（大仓库），不能在 UI 线程同步跑。
		// 入队即返回，应答由 GitWorkerLoop 经 WM_APP_BRIDGE_REPLY 回投。
		if (app.sessionCwd.empty()) {
			Reply(app, jsId, false, nullptr, "尚未选择项目目录");
			return;
		}
		GitJob job;
		job.jsId = jsId;
		job.method = method;
		job.cwd = app.sessionCwd; // 入队时复制：工作线程不读 AppState 的可变字段
		job.path = JsonStr(params, "file");
		job.origPath = JsonStr(params, "origPath");
		auto stagedIt = params.find("staged");
		job.staged = stagedIt != params.end() && stagedIt->is_boolean() && stagedIt->get<bool>();
		app.EnsureGitWorker();
		{
			std::lock_guard<std::mutex> lock(app.gitMtx_);
			app.gitPending_.push_back(std::move(job));
		}
		app.gitCv_.notify_all();
		return;
	}

	if (method == "files:tree") {
		// 树扫描要读目录 + 跑 git status，放后台线程（与 git 任务共用队列，
		// 因为二者都依赖 git 状态且都很短；会话扫描是重活，单独一套队列）。
		// cwd 允许显式指定：前端 S.cwd 与 sessionCwd 可能短暂不一致（切换项目瞬间），
		// 显式传参保证树和监听器看的永远是同一个目录。
		std::wstring treeCwd = Utf8ToWide(JsonStr(params, "cwd"));
		if (treeCwd.empty()) treeCwd = app.sessionCwd;
		if (treeCwd.empty()) {
			Reply(app, jsId, false, nullptr, "尚未选择项目目录");
			return;
		}
		int maxDepth = 4;
		auto depthIt = params.find("maxDepth");
		if (depthIt != params.end() && depthIt->is_number_integer()) {
			maxDepth = depthIt->get<int>();
			if (maxDepth < 0) maxDepth = 0;
			if (maxDepth > 8) maxDepth = 8;
		}
		GitJob job;
		job.jsId = jsId;
		job.method = "files:tree";
		job.cwd = treeCwd;
		job.path = std::to_string(maxDepth);
		job.origPath = JsonStr(params, "relDir");
		app.EnsureGitWorker();
		{
			std::lock_guard<std::mutex> lock(app.gitMtx_);
			app.gitPending_.push_back(std::move(job));
		}
		app.gitCv_.notify_all();
		return;
	}

	if (method == "files:read") {
		std::wstring readCwd = Utf8ToWide(JsonStr(params, "cwd"));
		if (readCwd.empty()) readCwd = app.sessionCwd;
		if (readCwd.empty()) {
			Reply(app, jsId, false, nullptr, "尚未选择项目目录");
			return;
		}
		GitJob job;
		job.jsId = jsId;
		job.method = "files:read";
		job.cwd = readCwd;
		job.path = JsonStr(params, "path");
		app.EnsureGitWorker();
		{
			std::lock_guard<std::mutex> lock(app.gitMtx_);
			app.gitPending_.push_back(std::move(job));
		}
		app.gitCv_.notify_all();
		return;
	}

	if (method == "files:watch") {
		auto onIt = params.find("on");
		const bool on = onIt != params.end() && onIt->is_boolean() && onIt->get<bool>();
		std::wstring watchCwd;
		if (on) {
			watchCwd = Utf8ToWide(JsonStr(params, "cwd"));
			if (watchCwd.empty()) watchCwd = app.sessionCwd;
			if (watchCwd.empty()) {
				Reply(app, jsId, false, nullptr, "尚未选择项目目录");
				return;
			}
		}
		LifecycleJob job;
		job.jsId = jsId;
		job.method = "files:watch";
		job.watchOn = on;
		job.cwd = std::move(watchCwd);
		app.EnsureLifecycleWorker();
		{
			std::lock_guard<std::mutex> lock(app.lifecycleMtx_);
			app.lifecyclePending_.push_back(std::move(job));
		}
		app.lifecycleCv_.notify_all();
		return;
	}

	if (method == "files:list") {
		// 递归扫目录（深度 8 / 上限 3000 文件），在大仓库上要几十到几百毫秒，
		// 不能在 UI 线程做 —— 这是 @ 补全与命令面板共用的热路径，每次输入都可能触发。
		if (app.sessionCwd.empty()) {
			Reply(app, jsId, true, json::array(), "");
			return;
		}
		GitJob job;
		job.jsId = jsId;
		job.method = "files:list";
		job.cwd = app.sessionCwd;
		app.EnsureGitWorker();
		{
			std::lock_guard<std::mutex> lock(app.gitMtx_);
			app.gitPending_.push_back(std::move(job));
		}
		app.gitCv_.notify_all();
		return;
	}

	if (method == "recents:get") {
		json arr = json::parse(app.recents.GetJson(), nullptr, false);
		Reply(app, jsId, true, arr.is_discarded() ? json::array() : arr, "");
		return;
	}

	if (method == "recents:remove") {
		app.recents.Remove(Utf8ToWide(JsonStr(params, "path")));
		Reply(app, jsId, true, true, "");
		return;
	}

	if (method == "recents:touch") {
		app.recents.Touch(Utf8ToWide(JsonStr(params, "path")));
		Reply(app, jsId, true, true, "");
		return;
	}

	if (method == "app:get-pi-path") {
		Reply(app, jsId, true, WideToUtf8(ResolvePiPath(app.recents.GetPiPath())), "");
		return;
	}

	if (method == "app:version") {
		Reply(app, jsId, true, GetExeVersion(), "");
		return;
	}

	if (method == "app:pi-version") {
		// 版本探测要 spawn 一个进程并等它退出（最长 3 秒）。UI 线程不能等：
		// 前端是 fire-and-forget 调用的，卡住的是整个消息循环。
		// 缓存命中直接回；否则丢给后台线程（复用 git worker 队列，避免再开一套）。
		const std::string cached = CachedPiVersionSnap().first;
		if (!cached.empty()) {
			Reply(app, jsId, true, cached, "");
			return;
		}
		GitJob job;
		job.jsId = jsId;
		job.method = "app:pi-version";
		app.EnsureGitWorker();
		{
			std::lock_guard<std::mutex> lock(app.gitMtx_);
			app.gitPending_.push_back(std::move(job));
		}
		app.gitCv_.notify_all();
		return;
	}

	if (method == "app:log-path") {
		Reply(app, jsId, true, WideToUtf8(LogFilePath()), "");
		return;
	}

	if (method == "app:open-log") {
		ShellOpen(LogFilePath());
		Reply(app, jsId, true, true, "");
		return;
	}

	if (method == "app:sessions-root") {
		Reply(app, jsId, true, WideToUtf8(PiSessionsRoot()), "");
		return;
	}

	if (method == "app:home-dir") {
		Reply(app, jsId, true, WideToUtf8(UserHome()), "");
		return;
	}

	if (method == "app:open-path") {
		// 只放行真实存在的目录（项目/会话文件夹入口），不给任意路径/文件/URL 开口子
		std::wstring target = Utf8ToWide(JsonStr(params, "path"));
		bool ok = !target.empty() && DirExists(target) && ShellOpen(target);
		Reply(app, jsId, true, ok ? std::string("") : "打开失败（目录不存在）", "");
		return;
	}

	if (method == "app:open-file-dir") {
		std::wstring targetCwd = Utf8ToWide(JsonStr(params, "cwd"));
		if (targetCwd.empty()) targetCwd = app.sessionCwd;
		std::wstring full;
		std::string err;
		if (targetCwd.empty() || !ResolveSafeChildPath(targetCwd, JsonStr(params, "path"), full, err)) {
			Reply(app, jsId, true, err.empty() ? "无效路径" : err, "");
			return;
		}
		if (!FileExists(full) && !DirExists(full)) {
			Reply(app, jsId, true, std::string("文件或目录不存在"), "");
			return;
		}
		std::wstring args = L"/select,\"" + full + L"\"";
		HINSTANCE r = ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
		bool ok = (INT_PTR)r > 32;
		Reply(app, jsId, true, ok ? std::string("") : "打开资源管理器失败", "");
		return;
	}

	if (method == "app:open-external") {
		// 仅放行 http/https（控制字符一并拒绝），交给系统默认浏览器
		std::string url = JsonStr(params, "url");
		std::string lower = ToLowerAscii(url);
		bool ok = (lower.rfind("http://", 0) == 0 || lower.rfind("https://", 0) == 0) &&
			url.find_first_of("\r\n\t") == std::string::npos && ShellOpen(Utf8ToWide(url));
		Reply(app, jsId, true, ok ? std::string("") : "仅支持打开 http/https 链接", "");
		return;
	}

	if (method == "app:open-pi-config") {
		std::wstring cfg = UserHome() + L"\\.pi\\agent";
		bool ok = ShellOpen(cfg);
		Reply(app, jsId, true, ok ? std::string("") : "打开失败", "");
		return;
	}

	if (method == "window:start-drag") {
		// 发起系统窗口拖动（ 顶栏 mousedown 触发）
		ReleaseCapture();
		SendMessageW(app.hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
		Reply(app, jsId, true, true, "");
		return;
	}

	if (method == "window:control") {
		std::string action = JsonStr(params, "action");
		if (action == "minimize") ShowWindow(app.hwnd, SW_MINIMIZE);
		else if (action == "maximize") ShowWindow(app.hwnd, IsZoomed(app.hwnd) ? SW_RESTORE : SW_MAXIMIZE);
		else if (action == "close") PostMessageW(app.hwnd, WM_CLOSE, 0, 0);
		else {
			Reply(app, jsId, false, nullptr, "未知窗口操作: " + action);
			return;
		}
		Reply(app, jsId, true, true, "");
		return;
	}

		Reply(app, jsId, false, nullptr, "未知方法: " + method);
	} catch (const std::exception& e) {
		LogLine(std::string("bridge exception: ") + e.what());
		Reply(app, jsId, false, nullptr, e.what());
	} catch (...) {
		// 非 std::exception 也不能逃出去：调用方是 COM 回调，抛出去即 terminate
		LogLine("bridge exception: unknown");
		Reply(app, jsId, false, nullptr, "内部错误");
	}
}