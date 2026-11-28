#include "git_util.h"
#include "util.h"

#include <algorithm>
#include <cwchar>

namespace {

// 统一的 git 调用：钉死参数，屏蔽用户配置。
// 每一条都不是可有可无的：
//   core.quotepath=false —— 否则中文/空格文件名会被转义成 \344\270\255 八进制，与 status 的 -z 输出对不上
//   color.ui=false       —— 用户若配 color.diff=always，ANSI 转义码会污染 diff 文本
//   --no-pager           —— 用户若配 core.pager，git 会去等分页器而挂住
//   diff.noprefix=false  —— 保持标准 a/ b/ 前缀，解析器依赖它切文件
std::wstring GitCmd(const std::wstring& cwd, const std::wstring& args) {
	// 剥除尾部反斜杠（驱动器根目录如 D:\ 改成 D:\.），防止 \" 被 CommandLineToArgvW 当成转义引号
	std::wstring safeCwd = TrimTrailingSep(cwd);
	if (safeCwd.size() == 2 && safeCwd[1] == L':') safeCwd += L"\\.";
	return L"git -C \"" + safeCwd + L"\""
		L" -c core.quotepath=false"
		L" -c color.ui=false"
		L" -c diff.noprefix=false"
		L" -c core.pager=cat"
		L" --no-pager " + args;
}

ProcResult RunGit(const std::wstring& cwd, const std::wstring& args, int timeoutMs = 15000) {
	return RunProcessCapture(GitCmd(cwd, args), cwd, timeoutMs, 8 * 1024 * 1024);
}

// 在仓库根执行带 pathspec 的命令。
// 为什么必须这样：status --porcelain 输出的路径恒为「仓库根相对」，
// 而 pathspec 是「相对 -C 指定的 cwd」解析的。项目目录是仓库子目录时，
// 用根相对路径当 pathspec 会匹配不到（diff 永远为空），更糟的是若存在
// 同名嵌套路径（sub/foo.txt 与 sub/sub/foo.txt）restore 会落到错的文件上
// —— 那是真实的改动丢失。统一在根上执行可让两边的基准一致。
ProcResult RunGitAtRoot(const std::wstring& repoRoot, const std::wstring& args, int timeoutMs = 15000) {
	return RunGit(repoRoot, args, timeoutMs);
}

// git 在 Windows 上的路径输出有时是 / 分隔，统一成 POSIX 相对路径
std::string NormalizeRel(std::string s) {
	for (auto& c : s) {
		if (c == '\\') c = '/';
	}
	// 去掉可能的 ./ 前缀
	while (s.rfind("./", 0) == 0) s.erase(0, 2);
	return s;
}

} // namespace

std::string GitRepoRoot(const std::wstring& cwd) {
	if (cwd.empty()) return {};
	auto r = RunGit(cwd, L"rev-parse --show-toplevel", 5000);
	if (!r.ok) {
		// 进程没起来（PATH 里没 git、cwd 已被删）—— 与"不是仓库"是两回事，
		// 混在一起会让 UI 显示"当前项目不是 git 仓库"，把用户引到错误方向。
		LogLine("git: rev-parse could not run (git missing or cwd inaccessible)");
		return {};
	}
	if (r.exitCode != 0) return {}; // 真正的"不是仓库"
	std::string root = r.out;
	while (!root.empty() && (root.back() == '\n' || root.back() == '\r' || root.back() == ' ')) root.pop_back();
	return root;
}

bool GitAvailable(const std::wstring& cwd) {
	auto r = RunGit(cwd, L"--version", 3000);
	return r.ok && r.exitCode == 0;
}

std::string RelativeToRepoRoot(const std::string& repoRoot, const std::string& absPath) {
	auto norm = [](std::string v) {
		for (auto& c : v) if (c == '\\') c = '/';
		while (!v.empty() && v.back() == '/') v.pop_back();
		return v;
	};
	const std::string root = norm(repoRoot);
	const std::string abs = norm(absPath);
	if (abs.size() <= root.size()) return {}; // 相等或在根之上
	if (_strnicmp(abs.c_str(), root.c_str(), root.size()) != 0) return {};
	if (abs[root.size()] != '/') return {};
	return abs.substr(root.size() + 1);
}

std::string GitCurrentBranch(const std::wstring& cwd) {	// 先试分支名，失败（分离 HEAD）取短 sha
	auto r = RunGit(cwd, L"rev-parse --abbrev-ref HEAD", 5000);
	if (r.ok && r.exitCode == 0) {
		std::string b = r.out;
		while (!b.empty() && (b.back() == '\n' || b.back() == '\r')) b.pop_back();
		if (!b.empty() && b != "HEAD") return b;
	}
	auto s = RunGit(cwd, L"rev-parse --short HEAD", 5000);
	if (s.ok && s.exitCode == 0) {
		std::string b = s.out;
		while (!b.empty() && (b.back() == '\n' || b.back() == '\r')) b.pop_back();
		return b.empty() ? std::string("(unknown)") : b;
	}
	return "(no commits)";
}

std::vector<GitFileEntry> GitStatus(const std::wstring& cwd) {
	std::vector<GitFileEntry> out;
	// -z：NUL 分隔，路径里的空格/换行/引号都不需要转义解析
	auto r = RunGit(cwd, L"status --porcelain=v1 -z --untracked-files=all");
	if (!r.ok || r.exitCode != 0) return out;

	size_t i = 0;
	const std::string& s = r.out;
	while (i + 2 < s.size()) {
		std::string xy = s.substr(i, 2);
		i += 2;
		// 跳过 XY 后的空格
		if (i < s.size() && s[i] == ' ') i++;
		size_t end = s.find('\0', i);
		if (end == std::string::npos) end = s.size();
		std::string path = s.substr(i, end - i);
		i = end + 1;

		// 重命名/复制：-z 模式下后面还跟一个原路径条目。
		// 保留它 —— 丢弃旧路径会让 discard 只回退新路径，
		// 旧路径的删除仍留在索引里（用户点完 discard，git status 依然红）。
		std::string origPath;
		if (xy[0] == 'R' || xy[0] == 'C' || xy[1] == 'R' || xy[1] == 'C') {
			size_t end2 = s.find('\0', i);
			if (end2 != std::string::npos) {
				origPath = NormalizeRel(s.substr(i, end2 - i));
				i = end2 + 1;
			}
		}
		if (path.empty()) continue;

		GitFileEntry e;
		e.path = NormalizeRel(path);
		e.origPath = origPath;
		e.status = xy;
		e.staged = (xy[0] != ' ' && xy[0] != '?');
		e.worktree = (xy.size() > 1 && xy[1] != ' ' && xy[1] != '?') || xy == "??";
		out.push_back(std::move(e));
	}
	return out;
}

GitDiffResult GitDiff(const std::wstring& cwd, const std::string& path, bool staged) {
	GitDiffResult result;
	// 必须在仓库根执行：path 是仓库根相对路径（来自 status），
	// 而 pathspec 相对 cwd 解析 —— 项目目录是子目录时会匹配不到。
	const std::string root = GitRepoRoot(cwd);
	if (root.empty()) return result;
	std::wstring args = L"diff --no-color --no-ext-diff --unified=3";
	if (staged) args += L" --cached";
	if (!path.empty()) args += L" -- \"" + Utf8ToWide(path) + L"\"";
	auto r = RunGitAtRoot(Utf8ToWide(root), args);
	// diff 有差异时退出码是 1；其他非 0 视为失败
	if (!r.ok || (r.exitCode != 0 && r.exitCode != 1)) return result;

	std::string cur;
	std::string curPath;
	auto flush = [&]() {
		if (cur.empty()) return;
		GitDiffBlock b;
		b.path = curPath;
		const size_t nl = cur.find('\n');
		b.header = nl == std::string::npos ? cur : cur.substr(0, nl);
		b.body = nl == std::string::npos ? std::string() : cur.substr(nl + 1);
		// 统计 +/-（跳过 +++/--- 文件头两行）
		size_t p = 0;
		while (p < b.body.size()) {
			size_t e = b.body.find('\n', p);
			if (e == std::string::npos) e = b.body.size();
			if (e > p) {
				const char c = b.body[p];
				const bool isFileHeader = b.body.compare(p, 4, "+++ ") == 0 || b.body.compare(p, 4, "--- ") == 0;
				if (!isFileHeader) {
					if (c == '+') b.plus++;
					else if (c == '-') b.minus++;
				}
			}
			p = e + 1;
		}
		if (b.body.find("Binary files") != std::string::npos) b.binary = true;
		result.blocks.push_back(std::move(b));
		cur.clear();
		curPath.clear();
	};

	size_t p = 0;
	while (p <= r.out.size()) {
		size_t e = r.out.find('\n', p);
		if (e == std::string::npos) e = r.out.size();
		std::string line = r.out.substr(p, e - p);
		if (line.rfind("diff --git ", 0) == 0) {
			flush();
			// 从 "diff --git a/x b/y" 取 b 侧路径：优先对称切分（避免路径本身含 " b/" 时 rfind 截断），重命名再回退 rfind
			const std::string rest = line.substr(11);
			if (rest.size() >= 5 && (rest.size() - 1) % 2 == 0) {
				const size_t half = (rest.size() - 1) / 2;
				if (half > 2 && rest[half] == ' ' &&
					rest.compare(0, 2, "a/") == 0 &&
					rest.compare(half + 1, 2, "b/") == 0 &&
					rest.compare(2, half - 2, rest, half + 3, half - 2) == 0) {
					curPath = NormalizeRel(rest.substr(half + 3));
				}
			}
			if (curPath.empty()) {
				size_t bpos = line.rfind(" b/");
				if (bpos != std::string::npos) curPath = NormalizeRel(line.substr(bpos + 3));
			}
			cur = line + "\n";
		} else if (!cur.empty()) {
			cur += line + "\n";
		}
		p = e + 1;
		if (e == r.out.size()) break;
	}
	flush();
	result.truncated = r.truncated;

	// 未跟踪文件 (??)：git diff 没有基线可比，直接读取文本按全新增行生成预览
	if (result.blocks.empty() && !result.truncated && !staged && !path.empty()) {
		std::wstring rootW = Utf8ToWide(root);
		std::string err;
		std::wstring fullPath;
		auto st = RunGitAtRoot(rootW, L"--literal-pathspecs status --porcelain=v1 -z --untracked-files=all -- \"" + Utf8ToWide(path) + L"\"");
		if (st.ok && st.exitCode == 0 && st.out.size() >= 2 && st.out.substr(0, 2) == "??" &&
			ResolveSafeChildPath(rootW, path, fullPath, err) && FileExists(fullPath)) {
			constexpr size_t kUntrackedCap = 512 * 1024;
			std::string raw = ReadFilePrefix(fullPath, kUntrackedCap + 1);
			if (raw.size() > kUntrackedCap) {
				result.truncated = true;
				raw.resize(kUntrackedCap);
			}
			GitDiffBlock b;
			b.path = path;
			b.header = "diff --git a/" + path + " b/" + path;
			if (IsBinaryBytes(raw)) {
				b.binary = true;
			} else if (raw.empty()) {
				b.body = "@@ -0,0 +0,0 @@\n";
			} else {
				std::string text = ToValidUtf8(raw);
				std::vector<std::string> lines;
				size_t lp = 0;
				while (lp < text.size()) {
					size_t le = text.find('\n', lp);
					if (le == std::string::npos) le = text.size();
					std::string ln = text.substr(lp, le - lp);
					if (!ln.empty() && ln.back() == '\r') ln.pop_back();
					lines.push_back(std::move(ln));
					if (le == text.size()) break;
					lp = le + 1;
				}
				b.body = "@@ -0,0 +1," + std::to_string(lines.size()) + " @@\n";
				for (const auto& ln : lines) {
					b.body += "+" + ln + "\n";
				}
				b.plus = (int)lines.size();
			}
			result.blocks.push_back(std::move(b));
		}
	}
	return result;
}

// git 在 Windows 上输出 POSIX 分隔符（C:/Users/...），宿主 API 用反斜杠。
// 比较路径前必须统一，否则前缀永远对不上（实测：把所有路径都判成"超出仓库范围"）。
std::wstring ToWinSep(std::wstring s) {
	for (auto& c : s) if (c == L'/') c = L'\\';
	return s;
}

bool GitPathIsSafe(const std::wstring& repoRoot, const std::string& relPath, std::string& error) {
	std::wstring dummy;
	return ResolveSafeChildPath(repoRoot, relPath, dummy, error);
}

std::string GitDiscard(const std::wstring& cwd, const std::string& path, bool staged,
	const std::string& origPath) {
	std::string error;
	std::string root = GitRepoRoot(cwd);
	if (root.empty()) return "当前目录不是 git 仓库";
	std::wstring rootW = Utf8ToWide(root);
	if (!GitPathIsSafe(rootW, path, error)) return error;
	if (!origPath.empty() && !GitPathIsSafe(rootW, origPath, error)) return error;

	// 探测目标当前状态：未跟踪 (??) 与索引新增 (A) 文件不在 HEAD 中，git restore 会直接报错。
	std::string xy;
	{
		auto st = RunGitAtRoot(rootW, L"--literal-pathspecs status --porcelain=v1 -z --untracked-files=all -- \"" + Utf8ToWide(path) + L"\"");
		if (st.ok && st.exitCode == 0 && st.out.size() >= 2) {
			xy = st.out.substr(0, 2);
		}
	}

	if (xy == "??") {
		std::wstring full = TrimTrailingSep(ToWinSep(rootW)) + L"\\" + ToWinSep(Utf8ToWide(path));
		if (!FileExists(full)) return {};
		if (!DeleteFileW(full.c_str())) {
			return "删除未跟踪文件失败（文件可能被占用或只读）";
		}
		return {};
	}

	if (staged && !xy.empty() && xy[0] == 'A' && origPath.empty()) {
		// 索引新增但尚未提交到 HEAD：git rm -f 同时从索引与工作区移除（兼容无提交的空仓库）
		auto r = RunGitAtRoot(rootW, L"--literal-pathspecs rm -f -- \"" + Utf8ToWide(path) + L"\"");
		if (!r.ok) return r.timedOut ? "git rm 超时" : "git rm 执行失败";
		if (r.exitCode != 0) {
			std::string msg = r.err;
			while (!msg.empty() && (msg.back() == '\n' || msg.back() == '\r')) msg.pop_back();
			return msg.empty() ? ("git rm 失败（exit " + std::to_string(r.exitCode) + "）") : msg;
		}
		return {};
	}

	// 注意：--literal-pathspecs 是全局选项，必须放在子命令之前；
	// 作用是把 path 当字面文件名，不解释成 glob —— 否则含 * ? [ 的文件名
	// 会匹配到别的文件。
	std::wstring args = L"--literal-pathspecs restore";
	if (staged) args += L" --staged --worktree";
	else args += L" --worktree";
	args += L" -- \"" + Utf8ToWide(path) + L"\"";
	// rename：新旧路径都要回退，否则旧路径的删除留在索引里
	if (!origPath.empty()) args += L" \"" + Utf8ToWide(origPath) + L"\"";

	// 在仓库根执行（path 是根相对路径，见 GitDiff 的说明）。
	// 子目录项目下用 cwd 会把路径解析错，最坏情况回退到同名嵌套文件。
	auto r = RunGitAtRoot(rootW, args);
	if (!r.ok) return r.timedOut ? "git restore 超时" : "git restore 执行失败";
	if (r.exitCode != 0) {
		std::string msg = r.err;
		while (!msg.empty() && (msg.back() == '\n' || msg.back() == '\r')) msg.pop_back();
		return msg.empty() ? ("git restore 失败（exit " + std::to_string(r.exitCode) + "）") : msg;
	}
	return {};
}
