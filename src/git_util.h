// git_util.h — Diff 审查页所需的最小 git 封装
//
// 设计要点：
//  - 所有 git 调用钉死参数（-c core.quotepath=false / -c color.ui=false / --no-pager），
//    不受用户 gitconfig 影响。用户的 color.diff=always 或 core.pager 会让输出不可解析或挂起。
//  - 路径一律相对仓库根，用 POSIX 分隔符（git 的输出格式）。
//  - discard 是破坏性操作：路径必须归一化后落在仓库内，且拒绝 .git/、符号链接、子模块。
#pragma once

#include <string>
#include <vector>

struct GitFileEntry {
	std::string path;    // 相对仓库根，POSIX 分隔符（rename 时是**新**路径）
	std::string origPath; // rename/copy 时的原路径；其他情况为空
	std::string status;  // 两字符状态（"M " / " M" / "A " / "D " / "??" …），保留 staged 信息
	bool staged = false; // 索引有改动
	bool worktree = false; // 工作区有改动
};

struct GitDiffBlock {
	std::string path;
	std::string header; // "diff --git a/... b/..."
	std::string body;   // hunk 内容（@@ 起）
	int plus = 0;       // +N
	int minus = 0;      // -M
	bool binary = false;
};

// diff 结果。truncated=true 表示输出超过抓取上限被截断 —— 此时 blocks 里的
// 内容是**不完整的**，前端必须明确告知用户，不能当成完整 diff 展示。
struct GitDiffResult {
	std::vector<GitDiffBlock> blocks;
	bool truncated = false;
};

// 仓库根（失败返回空串）。cwd 可以是子目录。
// 返回空串有两种原因（不是仓库 / git 不可用），需要区分时用 GitAvailable。
std::string GitRepoRoot(const std::wstring& cwd);

// git 是否可用（PATH 里能找到且能执行）。用于把"git 没装"与"不是仓库"分开。
bool GitAvailable(const std::wstring& cwd);

// absPath 相对 repoRoot 的 POSIX 路径；相等时返回空串。
// 用于把「仓库根相对」与「项目目录相对」两种基准对齐。
std::string RelativeToRepoRoot(const std::string& repoRoot, const std::string& absPath);

// 当前分支名；分离 HEAD 时返回短 sha。
std::string GitCurrentBranch(const std::wstring& cwd);

// git status --porcelain=v1 -z：不受空格/特殊字符影响，无需 C 引号解析
std::vector<GitFileEntry> GitStatus(const std::wstring& cwd);

// git diff（staged=true 时看索引相对 HEAD）。path 为空则全部文件。
GitDiffResult GitDiff(const std::wstring& cwd, const std::string& path, bool staged);

// 丢弃改动。staged=true 时连索引一起回退（--staged --worktree），否则只丢工作区。
// origPath 非空时（rename 场景）同时对原路径执行 restore —— 只回退新路径的话，
// 旧路径的删除仍留在索引里，用户点完 discard 状态依旧红。
// 返回空串表示成功，否则是错误信息（中文，可直接展示）。
std::string GitDiscard(const std::wstring& cwd, const std::string& path, bool staged,
	const std::string& origPath = "");

// 路径是否可安全操作：归一化后必须在仓库根内，且不是 .git/、符号链接、子模块
bool GitPathIsSafe(const std::wstring& repoRoot, const std::string& relPath, std::string& error);
