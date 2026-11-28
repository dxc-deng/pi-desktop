#include <windows.h>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

#include "bridge_contract.h"
#include "file_tree.h"
#include "git_util.h"
#include "pi_session.h"
#include "sessions_store.h"
#include "util.h"

namespace fs = std::filesystem;

namespace {

int g_failed = 0;
int g_passed = 0;

void Check(bool cond, const char* expr, const char* file, int line) {
	if (cond) {
		++g_passed;
	} else {
		++g_failed;
		std::cerr << "[FAIL] " << file << ":" << line << " -> " << expr << "\n";
	}
}

#define EXPECT(expr) Check(!!(expr), #expr, __FILE__, __LINE__)

struct TempDir {
	fs::path path;
	explicit TempDir(const char* tag) {
		wchar_t tmp[MAX_PATH]{};
		GetTempPathW(MAX_PATH, tmp);
		const DWORD pid = GetCurrentProcessId();
		static int seq = 0;
		path = fs::path(tmp) / (std::wstring(L"pi_desktop_test_") + Utf8ToWide(tag) + L"_" +
			std::to_wstring(pid) + L"_" + std::to_wstring(++seq));
		fs::create_directories(path);
		path = fs::canonical(path);
	}
	~TempDir() {
		std::error_code ec;
		fs::remove_all(path, ec);
	}
};

void WriteUtf8(const fs::path& p, const std::string& content) {
	fs::create_directories(p.parent_path());
	std::ofstream f(p, std::ios::binary | std::ios::trunc);
	f.write(content.data(), (std::streamsize)content.size());
}

void TestBridgeContract() {
	using nlohmann::json;
	std::string err;

	EXPECT(!ipc::Validate("no:such:method", json::object(), err));

	EXPECT(!ipc::Validate("session:start", json::object(), err));
	EXPECT(!ipc::Validate("session:start", { {"cwd", ""} }, err));
	EXPECT(!ipc::Validate("session:start", { {"cwd", 123} }, err));
	EXPECT(ipc::Validate("session:start", { {"cwd", "C:\\proj"} }, err));
	EXPECT(ipc::Validate("session:start", { {"cwd", "C:\\proj"}, {"sessionPath", "s.jsonl"} }, err));

	EXPECT(ipc::Validate("files:tree", { {"maxDepth", 4} }, err));
	EXPECT(ipc::Validate("files:tree", { {"maxDepth", 3}, {"cwd", "C:\\proj"}, {"relDir", "src"} }, err));
	EXPECT(!ipc::Validate("files:tree", { {"relDir", 42} }, err));

	EXPECT(!ipc::Validate("files:read", json::object(), err));
	EXPECT(ipc::Validate("files:read", { {"path", "src/main.cpp"} }, err));

	EXPECT(!ipc::Validate("app:open-file-dir", { {"path", ""} }, err));
	EXPECT(ipc::Validate("app:open-file-dir", { {"path", "README.md"}, {"cwd", "C:\\proj"} }, err));

	EXPECT(ipc::Validate("dialog:pick-pi", json::object(), err));
	EXPECT(ipc::Validate("config:get-pi-path", json::object(), err));
	EXPECT(ipc::Validate("config:set-pi-path", json::object(), err));
	EXPECT(ipc::Validate("config:set-pi-path", { {"path", "C:\\bin\\pi.exe"} }, err));
	EXPECT(!ipc::Validate("config:set-pi-path", { {"path", false} }, err));
}

void TestUtil() {
	const std::string sample = "你好 pi-desktop \xF0\x9F\x9A\x80";
	EXPECT(WideToUtf8(Utf8ToWide(sample)) == sample);

	EXPECT(!IsBinaryBytes("hello\nworld\tutf8"));
	EXPECT(IsBinaryBytes(std::string("abc\0def", 7)));

	EXPECT(FormatExecutableCommand(L"C:\\tools\\pi.cmd", L"--mode rpc")
		== L"cmd.exe /d /c \"\"C:\\tools\\pi.cmd\" --mode rpc\"");
	EXPECT(FormatExecutableCommand(L"C:\\tools\\pi.BAT", L"--version")
		== L"cmd.exe /d /c \"\"C:\\tools\\pi.BAT\" --version\"");
	EXPECT(FormatExecutableCommand(L"C:\\tools\\pi.exe", L"--mode rpc")
		== L"\"C:\\tools\\pi.exe\" --mode rpc");

	TempDir dir("util");
	const fs::path dummyPi = dir.path / "bin" / "custom-pi.exe";
	WriteUtf8(dummyPi, "MZ");
	const fs::path child = dir.path / "sub" / "notes.txt";
	WriteUtf8(child, "hello\n");
	WriteUtf8(dir.path / ".git" / "config", "[core]\n");

	// Preserve existing PI_DESKTOP_PI_PATH if set in environment
	wchar_t prevEnv[1024]{};
	DWORD prevLen = GetEnvironmentVariableW(L"PI_DESKTOP_PI_PATH", prevEnv, 1024);
	SetEnvironmentVariableW(L"PI_DESKTOP_PI_PATH", nullptr);
	EXPECT(PathEqualsInsensitive(ResolvePiPath(dummyPi.wstring()), dummyPi.wstring()));
	EXPECT(!PathEqualsInsensitive(ResolvePiPath(L"C:\\definitely_missing_pi_12345.exe"), L"C:\\definitely_missing_pi_12345.exe"));
	if (prevLen > 0) SetEnvironmentVariableW(L"PI_DESKTOP_PI_PATH", prevEnv);

	std::wstring fullOut;
	std::string err;
	EXPECT(ResolveSafeChildPath(dir.path.wstring(), "sub/notes.txt", fullOut, err));
	EXPECT(!ResolveSafeChildPath(dir.path.wstring(), "", fullOut, err));
	EXPECT(!ResolveSafeChildPath(dir.path.wstring(), "C:\\notes.txt", fullOut, err));
	EXPECT(!ResolveSafeChildPath(dir.path.wstring(), "/notes.txt", fullOut, err));
	EXPECT(!ResolveSafeChildPath(dir.path.wstring(), "../outside.txt", fullOut, err));
	EXPECT(!ResolveSafeChildPath(dir.path.wstring(), ".git/config", fullOut, err));
	EXPECT(!ResolveSafeChildPath(dir.path.wstring(), ".GIT/config", fullOut, err));
	EXPECT(!ResolveSafeChildPath(dir.path.wstring(), "sub/.git/hooks", fullOut, err));
}

void TestRecentsStore() {
	TempDir dir("store");
	const fs::path cfg = dir.path / "pi-desktop-config.json";
	{
		RecentsStore store(cfg.wstring());
		store.Touch(L"C:\\proj\\alpha");
		store.Touch(L"C:\\proj\\beta");
		store.SetApproval("writes");
		store.SetPiPath(L"C:\\custom\\pi.cmd");
		store.SetWindowState(10, 20, 1280, 800, true);
	}
	{
		RecentsStore reloaded(cfg.wstring());
		auto arr = nlohmann::json::parse(reloaded.GetJson());
		EXPECT(arr.size() == 2);
		EXPECT(arr[0]["path"] == "C:\\proj\\beta");
		EXPECT(reloaded.GetApproval() == "writes");
		EXPECT(reloaded.GetPiPath() == L"C:\\custom\\pi.cmd");
		int x = 0, y = 0, w = 0, h = 0;
		bool max = false;
		EXPECT(reloaded.GetWindowState(x, y, w, h, max));
		EXPECT(x == 10 && y == 20 && w == 1280 && h == 800 && max);

		reloaded.Remove(L"C:\\proj\\beta");
		reloaded.SetPiPath(L"");
		EXPECT(nlohmann::json::parse(reloaded.GetJson()).size() == 1);
		EXPECT(reloaded.GetPiPath().empty());

		// Concurrent thread safety check
		std::vector<std::thread> workers;
		for (int t = 0; t < 4; ++t) {
			workers.emplace_back([&, t]() {
				for (int i = 0; i < 15; ++i) {
					reloaded.Touch(L"C:\\proj\\item_" + std::to_wstring(t));
					(void)reloaded.GetJson();
					(void)reloaded.GetPiPath();
				}
			});
		}
		for (auto& wth : workers) wth.join();
	}

	// Verify ListSessions picks up the latest session_info rename
	TempDir sessRoot("sessions");
	wchar_t prevSessEnv[1024]{};
	DWORD prevSessLen = GetEnvironmentVariableW(L"PI_CODING_AGENT_SESSION_DIR", prevSessEnv, 1024);
	SetEnvironmentVariableW(L"PI_CODING_AGENT_SESSION_DIR", sessRoot.path.wstring().c_str());
	const fs::path sFile = sessRoot.path / "proj" / "demo.jsonl";
	const std::string projPath = "C:\\demo\\proj";
	WriteUtf8(sFile,
		nlohmann::json({ {"type", "session"}, {"id", "s1"}, {"cwd", projPath} }).dump() + "\n" +
		nlohmann::json({ {"type", "session_info"}, {"name", "Old Title"} }).dump() + "\n" +
		nlohmann::json({ {"type", "message"}, {"message", { {"role", "user"}, {"content", "hello world"} }} }).dump() + "\n" +
		nlohmann::json({ {"type", "session_info"}, {"name", "Latest Renamed Title"} }).dump() + "\n"
	);
	auto sessions = ListSessions(nullptr);
	EXPECT(sessions.size() == 1);
	EXPECT(sessions[0].name == "Latest Renamed Title");
	EXPECT(sessions[0].snippet == "hello world");
	SetEnvironmentVariableW(L"PI_CODING_AGENT_SESSION_DIR", prevSessLen > 0 ? prevSessEnv : nullptr);
}

void TestFileTree() {
	TempDir dir("tree");
	WriteUtf8(dir.path / "a" / "b" / "c" / "d" / "leaf.txt", "deep");
	WriteUtf8(dir.path / "node_modules" / "pkg" / "index.js", "skip");

	std::map<std::string, std::string> st;
	st["a/b/c/d/leaf.txt"] = " M";

	auto shallow = BuildFileTree(dir.path.wstring(), 1, st);
	EXPECT(shallow.size() == 1); // node_modules skipped
	EXPECT(shallow[0].name == "a");
	EXPECT(shallow[0].gitStatus == " M");
	EXPECT(shallow[0].children.size() == 1);
	EXPECT(shallow[0].children[0].name == "b");
	EXPECT(shallow[0].children[0].truncated);

	auto sub = BuildFileTree(dir.path.wstring(), 3, st, "a/b");
	EXPECT(sub.size() == 1);
	EXPECT(sub[0].relPath == "a/b/c");
	EXPECT(sub[0].gitStatus == " M");

	EXPECT(BuildFileTree(dir.path.wstring(), 2, st, "../escape").empty());
	EXPECT(BuildFileTree(dir.path.wstring(), 2, st, ".git").empty());
}

void TestGitUtil() {
	TempDir dir("git");
	if (!GitAvailable(dir.path.wstring())) {
		std::cout << "[SKIP] git not found in PATH, skipping TestGitUtil\n";
		return;
	}
	auto run = [&](const std::wstring& args) {
		return RunProcessCapture(L"git " + args, dir.path.wstring(), 10000, 1024 * 1024);
	};
	EXPECT(run(L"init").exitCode == 0);
	run(L"config user.email test@example.com");
	run(L"config user.name TestUser");

	WriteUtf8(dir.path / "tracked.txt", "line1\nline2\n");
	WriteUtf8(dir.path / "dual.txt", "base\n");
	EXPECT(run(L"add .").exitCode == 0);
	EXPECT(run(L"commit -m init").exitCode == 0);

	// 1. Untracked file diff preview
	WriteUtf8(dir.path / "untracked.txt", "alpha\nbeta\n");
	auto utDiff = GitDiff(dir.path.wstring(), "untracked.txt", false);
	EXPECT(utDiff.blocks.size() == 1);
	EXPECT(utDiff.blocks[0].plus == 2);
	EXPECT(!utDiff.blocks[0].binary);

	// 2. Dual-state (MM): stage one edit, then write another worktree edit
	WriteUtf8(dir.path / "dual.txt", "base\nstaged_line\n");
	EXPECT(run(L"add dual.txt").exitCode == 0);
	WriteUtf8(dir.path / "dual.txt", "base\nstaged_line\nworktree_line\n");

	auto entries = GitStatus(dir.path.wstring());
	bool foundDual = false;
	bool foundUntracked = false;
	for (const auto& e : entries) {
		if (e.path == "dual.txt") {
			foundDual = true;
			EXPECT(e.staged && e.worktree);
			EXPECT(e.status == "MM");
		}
		if (e.path == "untracked.txt") {
			foundUntracked = true;
			EXPECT(!e.staged && e.worktree);
		}
	}
	EXPECT(foundDual);
	EXPECT(foundUntracked);

	auto stagedDiff = GitDiff(dir.path.wstring(), "dual.txt", true);
	auto worktreeDiff = GitDiff(dir.path.wstring(), "dual.txt", false);
	EXPECT(!stagedDiff.blocks.empty() && stagedDiff.blocks[0].body.find("+staged_line") != std::string::npos);
	EXPECT(!worktreeDiff.blocks.empty() && worktreeDiff.blocks[0].body.find("+worktree_line") != std::string::npos);

	// 3. Discard untracked & safety checks
	std::string safeErr;
	EXPECT(!GitPathIsSafe(dir.path.wstring(), ".git/HEAD", safeErr));
	EXPECT(!GitPathIsSafe(dir.path.wstring(), "../evil.txt", safeErr));
	EXPECT(GitDiscard(dir.path.wstring(), "untracked.txt", false).empty());
	EXPECT(!fs::exists(dir.path / "untracked.txt"));
}

void TestPiSessionCleanup() {
	TempDir dir("proc");
	const fs::path script = dir.path / "sleep_helper.cmd";
	// Wait for stdin EOF (`more` exits as soon as stdin closes) or stay alive until Job Object kill
	WriteUtf8(script, "@echo off\r\necho {\"type\":\"ready\"}\r\nping -n 30 127.0.0.1 >nul\r\n");

	PiSession sess;
	std::string err;
	bool started = sess.start(
		script.wstring(),
		dir.path.wstring(),
		{},
		[](const std::string&) {},
		[](int, const std::string&) {},
		&err);
	EXPECT(started);
	EXPECT(sess.running());
	const ULONGLONG t0 = GetTickCount64();
	sess.stop();
	const ULONGLONG elapsed = GetTickCount64() - t0;
	EXPECT(!sess.running());
	// ping ignores stdin EOF so Job Object should terminate cleanly after ~5s grace period
	EXPECT(elapsed < 9000);
}

} // namespace

int main() {
	SetConsoleOutputCP(CP_UTF8);
	TestBridgeContract();
	TestUtil();
	TestRecentsStore();
	TestFileTree();
	TestGitUtil();
	TestPiSessionCleanup();

	std::cout << "pi-desktop-tests: " << g_passed << " passed, " << g_failed << " failed.\n";
	return g_failed == 0 ? 0 : 1;
}
