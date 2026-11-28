#include "file_tree.h"
#include "util.h"

#include <algorithm>
#include <windows.h>

namespace {

// 与 bridge.cpp 的 @ 提及扫描保持一致的跳过规则。
// 两处都要维护是有意的：@ 提及要"尽量全"（补全用），文件树要"尽量快"（渲染用），
// 但跳过哪些目录必须一致，否则同一项目在两个功能里看到的东西不一样。
bool SkipDir(const std::wstring& name) {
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

constexpr size_t kMaxChildrenPerDir = 500;

// git 状态的"严重程度"排序：目录汇总时取最大的。
// 冲突(U)必须排在删除(D)之前 —— "UD"（我方改、对方删）是冲突，
// 先判 D 会把它降级成普通删除，用户就看不到"这里需要手工解决"。
int StatusRank(const std::string& s) {
	if (s.empty()) return 0;
	if (s.find('U') != std::string::npos) return 5;
	if (s == "??") return 1;
	if (s.find('D') != std::string::npos) return 4;
	if (s.find('A') != std::string::npos) return 3;
	return 2; // M / R
}

std::string StatusFromRank(int rank) {
	if (rank <= 0) return {};
	if (rank >= 4) return " D";
	if (rank == 3) return "A ";
	if (rank == 1) return "??";
	return " M";
}

std::string RelJoin(const std::string& rel, const std::string& name) {
	return rel.empty() ? name : rel + "/" + name;
}

void Walk(const std::wstring& dir, const std::string& rel, int depth, int maxDepth,
	const std::map<std::string, std::string>& gitMap, std::vector<FileTreeNode>* out) {
	WIN32_FIND_DATAW fd{};
	HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
	if (h == INVALID_HANDLE_VALUE) return;

	std::vector<FileTreeNode> dirs;
	std::vector<FileTreeNode> files;
	do {
		std::wstring wn = fd.cFileName;
		if (wn == L"." || wn == L"..") continue;
		if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue; // 符号链接/子模块
		const bool isDir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
		if (isDir && SkipDir(wn)) continue;

		// 跳过已知的大体积/无关文件，避免树被噪声填满
		if (!isDir) {
			std::wstring lower = ToLowerW(wn);
			static const wchar_t* kSkipExt[] = { L".lock", L".log" };
			bool skip = false;
			for (const wchar_t* e : kSkipExt) {
				if (lower.size() > wcslen(e) && lower.compare(lower.size() - wcslen(e), wcslen(e), e) == 0) { skip = true; break; }
			}
			if (skip) continue;
		}

		FileTreeNode node;
		node.name = WideToUtf8(wn);
		node.relPath = RelJoin(rel, node.name);
		node.isDir = isDir;
		auto it = gitMap.find(node.relPath);
		if (it != gitMap.end()) node.gitStatus = it->second;

		if (isDir) {
			if (depth < maxDepth) {
				Walk(dir + L"\\" + wn, node.relPath, depth + 1, maxDepth, gitMap, &node.children);
			} else {
				// 只在目录确实还有内容时才标 truncated。
				// 无条件标会让每个达到深度上限的空目录都显示 "…"，像是在说"还有更多"。
				WIN32_FIND_DATAW probe{};
				HANDLE ph = FindFirstFileW((dir + L"\\" + wn + L"\\*").c_str(), &probe);
				if (ph != INVALID_HANDLE_VALUE) {
					do {
						std::wstring pn = probe.cFileName;
						if (pn != L"." && pn != L"..") { node.truncated = true; break; }
					} while (FindNextFileW(ph, &probe));
					FindClose(ph);
				}
				if (node.truncated) {
					// 超出深度未继续向下扫描时，仍从 gitMap 前缀汇总更深层的改动状态
					const std::string prefix = node.relPath + "/";
					int best = StatusRank(node.gitStatus);
					for (auto gitIt = gitMap.lower_bound(prefix);
						gitIt != gitMap.end() && gitIt->first.rfind(prefix, 0) == 0;
						++gitIt) {
						const int r = StatusRank(gitIt->second);
						if (r > best) best = r;
					}
					if (best > 0 && node.gitStatus.empty()) node.gitStatus = StatusFromRank(best);
				}
			}
			RollupDirStatus(node);
			dirs.push_back(std::move(node));
		} else {
			files.push_back(std::move(node));
		}
		if (dirs.size() + files.size() >= kMaxChildrenPerDir) break;
	} while (FindNextFileW(h, &fd));
	FindClose(h);

	// 目录在前，同类按名称排序（大小写不敏感，与资源管理器一致）
	auto byName = [](const FileTreeNode& a, const FileTreeNode& b) {
		std::wstring wa = Utf8ToWide(a.name);
		std::wstring wb = Utf8ToWide(b.name);
		return _wcsicmp(wa.c_str(), wb.c_str()) < 0;
	};
	std::sort(dirs.begin(), dirs.end(), byName);
	std::sort(files.begin(), files.end(), byName);

	out->insert(out->end(), dirs.begin(), dirs.end());
	out->insert(out->end(), files.begin(), files.end());
}

} // namespace

void RollupDirStatus(FileTreeNode& node) {
	if (!node.isDir) return;
	int best = StatusRank(node.gitStatus);
	for (auto& c : node.children) {
		RollupDirStatus(c);
		int r = StatusRank(c.gitStatus);
		if (r > best) best = r;
	}
	// 目录自身没有直接状态但子项有改动时，给一个代表性标记供前端上色
	if (best == 0) node.gitStatus.clear();
	else if (node.gitStatus.empty()) node.gitStatus = StatusFromRank(best);
}

std::vector<FileTreeNode> BuildFileTree(const std::wstring& root, int maxDepth,
	const std::map<std::string, std::string>& gitStatusMap,
	const std::string& relDir) {
	std::vector<FileTreeNode> out;
	std::wstring base = TrimTrailingSep(root);
	if (base.empty() || !DirExists(base)) return out;
	if (maxDepth < 0) maxDepth = 0;

	if (relDir.empty()) {
		Walk(base, "", 0, maxDepth, gitStatusMap, &out);
		return out;
	}

	std::wstring subFull;
	std::string err;
	if (!ResolveSafeChildPath(base, relDir, subFull, err) || !DirExists(subFull)) return out;
	std::string cleanRel = relDir;
	for (auto& c : cleanRel) if (c == '\\') c = '/';
	while (!cleanRel.empty() && cleanRel.back() == '/') cleanRel.pop_back();
	while (cleanRel.rfind("./", 0) == 0) cleanRel.erase(0, 2);
	Walk(subFull, cleanRel, 0, maxDepth, gitStatusMap, &out);
	return out;
}
