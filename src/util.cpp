#include "util.h"

#include <shlobj.h>
#include <shellapi.h>
#include <algorithm>
#include <cstdio>
#include <cwchar>
#include <cwctype>
#include <mutex>
#include <vector>

std::string WideToUtf8(std::wstring_view w) {
	if (w.empty()) return {};
	int len = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
	std::string out(len, '\0');
	WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), out.data(), len, nullptr, nullptr);
	return out;
}

std::wstring Utf8ToWide(std::string_view s) {
	if (s.empty()) return {};
	int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
	std::wstring out(len, L'\0');
	MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), out.data(), len);
	return out;
}

std::wstring KnownFolder(REFKNOWNFOLDERID id) {
	PWSTR p = nullptr;
	if (FAILED(SHGetKnownFolderPath(id, KF_FLAG_DEFAULT, nullptr, &p)) || !p) return {};
	std::wstring out(p);
	CoTaskMemFree(p);
	return out;
}

std::wstring UserHome() { return KnownFolder(FOLDERID_Profile); }
std::wstring AppDataRoaming() { return KnownFolder(FOLDERID_RoamingAppData); }
std::wstring AppDataLocal() { return KnownFolder(FOLDERID_LocalAppData); }

std::wstring ExeDir() {
	// 缓冲区给足：安装路径超过 MAX_PATH 时，GetModuleFileNameW 返回的是
	// "缓冲区已填满"，此时 wstring(buf, MAX_PATH) 会带上系统写入的终止 NUL，
	// 路径尾部被截掉一个字符 —— WebRoot()/ResourcesDir() 随之找不到 → 白屏。
	std::wstring buf(32768, L'\0');
	DWORD n = GetModuleFileNameW(nullptr, buf.data(), (DWORD)buf.size());
	if (n == 0 || n >= buf.size()) {
		buf.resize(MAX_PATH);
		n = GetModuleFileNameW(nullptr, buf.data(), (DWORD)buf.size());
	}
	buf.resize(n);
	size_t slash = buf.find_last_of(L"\\/");
	return slash == std::wstring::npos ? buf : buf.substr(0, slash);
}

std::wstring ResourcesDir() {
	std::wstring a = ExeDir() + L"\\resources";
	if (DirExists(a)) return a;
	return ExeDir() + L"\\..\\resources";
}

std::wstring TrimTrailingSep(std::wstring path) {
	while (!path.empty() && (path.back() == L'\\' || path.back() == L'/')) path.pop_back();
	return path;
}

bool FileExists(const std::wstring& path) {
	DWORD a = GetFileAttributesW(path.c_str());
	return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

bool DirExists(const std::wstring& path) {
	DWORD a = GetFileAttributesW(path.c_str());
	return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

uint64_t FileMTimeMs(const std::wstring& path) {
	WIN32_FILE_ATTRIBUTE_DATA fad;
	if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad)) return 0;
	ULARGE_INTEGER t;
	t.LowPart = fad.ftLastWriteTime.dwLowDateTime;
	t.HighPart = fad.ftLastWriteTime.dwHighDateTime;
	return t.QuadPart / 10000ULL; // 100ns → ms
}

std::string ReadFilePrefix(const std::wstring& path, size_t maxBytes) {
	HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
		nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (h == INVALID_HANDLE_VALUE) return {};
	std::string out;
	out.resize(maxBytes);
	DWORD read = 0;
	ReadFile(h, out.data(), (DWORD)maxBytes, &read, nullptr);
	CloseHandle(h);
	out.resize(read);
	return out;
}

bool EnsureDir(const std::wstring& path) {
	if (path.empty()) return false;
	if (DirExists(path)) return true;
	std::wstring parent = path;
	size_t slash = parent.find_last_of(L"\\/");
	if (slash != std::wstring::npos && slash > 0) {
		EnsureDir(parent.substr(0, slash));
	}
	return CreateDirectoryW(path.c_str(), nullptr) || DirExists(path);
}

std::string ReadFileAll(const std::wstring& path) {
	// 硬上限：调用方（图片附件）本来就限制 5MB，这里略放宽。
	// 没有上限的话，用户选中一个 3GB 的视频会先 resize(3GB) 再判断 ——
	// bad_alloc 或直接把进程顶爆。
	constexpr ULONGLONG kMaxRead = 8ull * 1024 * 1024;
	HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
		nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (h == INVALID_HANDLE_VALUE) return {};
	LARGE_INTEGER size{};
	std::string out;
	if (GetFileSizeEx(h, &size) && size.QuadPart > 0 && (ULONGLONG)size.QuadPart <= kMaxRead) {
		// 分块读：单次 ReadFile 的长度参数是 DWORD，大文件会被截断
		out.resize((size_t)size.QuadPart);
		size_t done = 0;
		while (done < out.size()) {
			DWORD chunk = (DWORD)std::min<size_t>(out.size() - done, 1u << 20);
			DWORD read = 0;
			if (!ReadFile(h, out.data() + done, chunk, &read, nullptr) || read == 0) break;
			done += read;
		}
		out.resize(done);
	}
	CloseHandle(h);
	return out;
}

std::string Base64Encode(const std::string& data) {
	static const char tbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	std::string out;
	out.reserve((data.size() + 2) / 3 * 4);
	size_t i = 0;
	while (i + 2 < data.size()) {
		unsigned n = ((unsigned char)data[i] << 16) | ((unsigned char)data[i + 1] << 8) | (unsigned char)data[i + 2];
		out.push_back(tbl[(n >> 18) & 63]);
		out.push_back(tbl[(n >> 12) & 63]);
		out.push_back(tbl[(n >> 6) & 63]);
		out.push_back(tbl[n & 63]);
		i += 3;
	}
	size_t rem = data.size() - i;
	if (rem == 1) {
		unsigned n = (unsigned char)data[i] << 16;
		out.push_back(tbl[(n >> 18) & 63]);
		out.push_back(tbl[(n >> 12) & 63]);
		out.push_back('=');
		out.push_back('=');
	} else if (rem == 2) {
		unsigned n = ((unsigned char)data[i] << 16) | ((unsigned char)data[i + 1] << 8);
		out.push_back(tbl[(n >> 18) & 63]);
		out.push_back(tbl[(n >> 12) & 63]);
		out.push_back(tbl[(n >> 6) & 63]);
		out.push_back('=');
	}
	return out;
}

bool WriteTextFile(const std::wstring& path, const std::string& text) {
	// 先写同目录临时文件再原子替换：写到一半崩溃/断电不会留下被截断的配置
	std::wstring tmp = path + L".tmp";
	HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (h == INVALID_HANDLE_VALUE) return false;
	DWORD written = 0;
	BOOL ok = WriteFile(h, text.data(), (DWORD)text.size(), &written, nullptr);
	CloseHandle(h);
	if (!ok || written != text.size()) {
		DeleteFileW(tmp.c_str());
		return false;
	}
	if (!MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
		DeleteFileW(tmp.c_str());
		return false;
	}
	return true;
}

std::wstring PiSessionsRoot() {
	DWORD n = GetEnvironmentVariableW(L"PI_CODING_AGENT_SESSION_DIR", nullptr, 0);
	if (n > 0) {
		std::wstring buf(n, L'\0');
		GetEnvironmentVariableW(L"PI_CODING_AGENT_SESSION_DIR", buf.data(), n);
		buf.resize(wcslen(buf.c_str()));
		if (!buf.empty()) return buf;
	}
	return UserHome() + L"\\.pi\\agent\\sessions";
}

std::wstring AppDataDir() { return AppDataRoaming() + L"\\pi Desktop"; }

std::wstring ResolvePiPath(const std::wstring& configuredPath) {
	DWORD n = GetEnvironmentVariableW(L"PI_DESKTOP_PI_PATH", nullptr, 0);
	if (n > 0) {
		std::wstring buf(n, L'\0');
		GetEnvironmentVariableW(L"PI_DESKTOP_PI_PATH", buf.data(), n);
		buf.resize(wcslen(buf.c_str()));
		if (!buf.empty() && FileExists(buf)) return buf;
	}
	if (!configuredPath.empty() && FileExists(configuredPath)) return configuredPath;
	// PATH 查找（优先 pi.exe，兼容 npm 全局安装的 pi.cmd）
	wchar_t found[MAX_PATH];
	if (SearchPathW(nullptr, L"pi.exe", nullptr, MAX_PATH, found, nullptr) > 0) return found;
	if (SearchPathW(nullptr, L"pi.cmd", nullptr, MAX_PATH, found, nullptr) > 0) return found;

	return L"pi.exe";
}

bool IsBinaryBytes(const std::string& data) {
	return data.find('\0') != std::string::npos;
}

bool ResolveSafeChildPath(const std::wstring& root, const std::string& relPath,
	std::wstring& fullOut, std::string& error) {
	if (relPath.empty()) { error = "路径为空"; return false; }
	if (relPath.find(':') != std::string::npos || relPath[0] == '/' || relPath[0] == '\\') {
		error = "只接受项目内的相对路径";
		return false;
	}
	auto toWin = [](std::wstring s) {
		for (auto& c : s) if (c == L'/') c = L'\\';
		return s;
	};
	std::wstring rel = toWin(Utf8ToWide(relPath));
	std::wstring cleanRoot = TrimTrailingSep(toWin(root));
	if (cleanRoot.empty()) { error = "根目录无效"; return false; }

	std::wstring full(32768, L'\0');
	std::wstring joined = cleanRoot + L"\\" + rel;
	DWORD n = GetFullPathNameW(joined.c_str(), (DWORD)full.size(), full.data(), nullptr);
	if (n == 0 || n >= full.size()) { error = "路径无效"; return false; }
	full.resize(n);
	full = toWin(full);
	if (full.size() <= cleanRoot.size() ||
		_wcsnicmp(full.c_str(), cleanRoot.c_str(), cleanRoot.size()) != 0 ||
		full[cleanRoot.size()] != L'\\') {
		error = "路径超出项目范围";
		return false;
	}

	// 拒绝 .git 目录及内部任意路径（大小写不敏感）
	std::wstring lowerRel = ToLowerW(full.substr(cleanRoot.size() + 1));
	if (lowerRel.rfind(L".git\\", 0) == 0 || lowerRel == L".git" ||
		lowerRel.find(L"\\.git\\") != std::wstring::npos ||
		(lowerRel.size() >= 5 && lowerRel.compare(lowerRel.size() - 5, 5, L"\\.git") == 0)) {
		error = "不能操作 .git 目录";
		return false;
	}

	// 拒绝符号链接/联接点/子模块（从 root 逐段检查 reparse point，防中间目录符号链接绕过）
	size_t pos = cleanRoot.size();
	for (;;) {
		size_t next = full.find(L'\\', pos + 1);
		std::wstring prefix = (next == std::wstring::npos) ? full : full.substr(0, next);
		WIN32_FILE_ATTRIBUTE_DATA fad{};
		if (GetFileAttributesExW(prefix.c_str(), GetFileExInfoStandard, &fad)) {
			if (fad.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
				error = "不支持符号链接或子模块";
				return false;
			}
		}
		if (next == std::wstring::npos) break;
		pos = next;
	}
	fullOut = std::move(full);
	return true;
}

std::wstring FormatExecutableCommand(const std::wstring& exePath, const std::wstring& args) {
	std::wstring inner = L"\"" + exePath + L"\"";
	if (!args.empty()) inner += L" " + args;
	std::wstring lower = ToLowerW(exePath);
	const bool isBatch = (lower.size() >= 4 && (lower.compare(lower.size() - 4, 4, L".cmd") == 0 ||
		lower.compare(lower.size() - 4, 4, L".bat") == 0));
	if (isBatch) return L"cmd.exe /d /c \"" + inner + L"\"";
	return inner;
}

bool ShellOpen(const std::wstring& path) {
	HINSTANCE r = ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
	return (INT_PTR)r > 32;
}

void LogLine(const std::string& line) {
	static std::mutex mtx;
	std::lock_guard<std::mutex> lock(mtx);
	std::wstring dir = AppDataDir();
	EnsureDir(dir);
	std::wstring file = dir + L"\\native-log.txt";
	// 超过 2MB 轮转一次（ native-log.1.txt），避免日志无限增长
	WIN32_FILE_ATTRIBUTE_DATA fad;
	if (GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &fad) && fad.nFileSizeLow > 2 * 1024 * 1024) {
		std::wstring rolled = dir + L"\\native-log.1.txt";
		DeleteFileW(rolled.c_str());
		MoveFileW(file.c_str(), rolled.c_str());
	}
	HANDLE h = CreateFileW(file.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (h == INVALID_HANDLE_VALUE) return;
	std::string out = line + "\r\n";
	DWORD written = 0;
	WriteFile(h, out.data(), (DWORD)out.size(), &written, nullptr);
	CloseHandle(h);
}

std::string ToLowerAscii(std::string s) {
	std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
	return s;
}

std::wstring ToLowerW(std::wstring s) {
	std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) { return (wchar_t)std::towlower(c); });
	return s;
}

bool PathEqualsInsensitive(const std::wstring& a, const std::wstring& b) {
	return ToLowerW(TrimTrailingSep(a)) == ToLowerW(TrimTrailingSep(b));
}

std::string GetExeVersion() {
	std::wstring path(32768, L'\0');
	DWORD n = GetModuleFileNameW(nullptr, path.data(), (DWORD)path.size());
	if (n == 0 || n >= path.size()) return {};
	path.resize(n);
	DWORD dummy = 0;
	DWORD size = GetFileVersionInfoSizeW(path.c_str(), &dummy);
	if (!size) return {};
	std::vector<BYTE> buf(size);
	if (!GetFileVersionInfoW(path.c_str(), 0, size, buf.data())) return {};
	// 优先取字符串版本（ 如 0.2.3-beta.1）
	struct LangCp { WORD lang; WORD cp; };
	LangCp* trans = nullptr;
	UINT transLen = 0;
	if (VerQueryValueW(buf.data(), L"\\VarFileInfo\\Translation", (void**)&trans, &transLen) &&
		transLen >= sizeof(LangCp) && trans) {
		wchar_t sub[128]{};
		swprintf(sub, 128, L"\\StringFileInfo\\%04x%04x\\FileVersion", trans->lang, trans->cp);
		wchar_t* val = nullptr;
		UINT valLen = 0;
		if (VerQueryValueW(buf.data(), sub, (void**)&val, &valLen) && val && valLen > 1) {
			std::wstring text(val, valLen - 1);
			while (!text.empty() && (text.back() == L'\0' || text.back() == L' ')) text.pop_back();
			if (!text.empty()) return WideToUtf8(text);
		}
	}
	VS_FIXEDFILEINFO* info = nullptr;
	UINT len = 0;
	if (!VerQueryValueW(buf.data(), L"\\", (void**)&info, &len) || !info) return {};
	char out[64];
	snprintf(out, sizeof(out), "%u.%u.%u.%u",
		(unsigned)HIWORD(info->dwFileVersionMS), (unsigned)LOWORD(info->dwFileVersionMS),
		(unsigned)HIWORD(info->dwFileVersionLS), (unsigned)LOWORD(info->dwFileVersionLS));
	return out;
}

std::string GetPiVersion(const std::wstring& piPath) {
	if (piPath.empty() || !FileExists(piPath)) return {};
	SECURITY_ATTRIBUTES sa{};
	sa.nLength = sizeof(sa);
	sa.bInheritHandle = TRUE;
	HANDLE outRead = nullptr, outWrite = nullptr;
	if (!CreatePipe(&outRead, &outWrite, &sa, 0)) return {};
	SetHandleInformation(outRead, HANDLE_FLAG_INHERIT, 0);
	HANDLE nul = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);

	STARTUPINFOW si{};
	si.cb = sizeof(si);
	si.dwFlags = STARTF_USESTDHANDLES;
	si.hStdInput = nul;
	si.hStdOutput = outWrite;
	si.hStdError = nul;
	PROCESS_INFORMATION pi{};
	std::wstring cmdMutable = FormatExecutableCommand(piPath, L"--version");
	BOOL ok = CreateProcessW(nullptr, cmdMutable.data(), nullptr, nullptr, TRUE,
		CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
	CloseHandle(outWrite);
	if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
	if (!ok) {
		CloseHandle(outRead);
		return {};
	}
	// 轮询读取，不阻塞在 ReadFile 上：pi 卡住不退出时到点强杀，调用线程不会被无限挂起
	//（旧实现等 3s 后直接 ReadFile，若子进程一直持有管道写端会永久阻塞）
	std::string raw;
	char chunk[1024];
	auto drain = [&]() {
		for (;;) {
			DWORD avail = 0;
			if (!PeekNamedPipe(outRead, nullptr, 0, nullptr, &avail, nullptr) || avail == 0) return;
			DWORD n = 0;
			const DWORD toRead = (DWORD)sizeof(chunk) < avail ? (DWORD)sizeof(chunk) : avail;
			if (!ReadFile(outRead, chunk, toRead, &n, nullptr) || n == 0) return;
			raw.append(chunk, n);
			if (raw.size() > 4096) return;
		}
	};
	const ULONGLONG deadline = GetTickCount64() + 3000;
	for (;;) {
		drain();
		if (WaitForSingleObject(pi.hProcess, 20) == WAIT_OBJECT_0) break;
		if (GetTickCount64() >= deadline) {
			TerminateProcess(pi.hProcess, 1);
			WaitForSingleObject(pi.hProcess, 1000);
			break;
		}
	}
	drain(); // 进程退出后管道里可能还有残余输出
	CloseHandle(outRead);
	CloseHandle(pi.hThread);
	CloseHandle(pi.hProcess);
	while (!raw.empty() && (raw.back() == '\r' || raw.back() == '\n' || raw.back() == ' ' || raw.back() == '\t')) raw.pop_back();
	size_t start = 0;
	while (start < raw.size() && (raw[start] == ' ' || raw[start] == '\t')) ++start;
	if (start) raw.erase(0, start);
	return raw;
}

std::wstring LogFilePath() {
	return AppDataDir() + L"\\native-log.txt";
}

// stderr/stdout 是任意字节流（可能是 GBK/ANSI）；进 JSON 前必须转成合法 UTF-8
std::string ToValidUtf8(const std::string& s) {
	if (s.empty()) return s;
	// 显式清错再探测：直接读上一次的 GetLastError 可能拿到与本调用无关的
	// 陈旧值（如 ERROR_INSUFFICIENT_BUFFER），导致非法 UTF-8 被原样放过，
	// 后续 json::dump() 抛 type_error 316。
	SetLastError(ERROR_SUCCESS);
	int wlen = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), (int)s.size(), nullptr, 0);
	if (wlen > 0) return s; // 已是合法 UTF-8
	if (GetLastError() != ERROR_NO_UNICODE_TRANSLATION) {
		// 理论上不会走到；保守起见仍按 ANSI 尝试一次，失败就返回空串
		// （宁可丢日志内容，也不能让非法字节进 JSON）
	}
	wlen = MultiByteToWideChar(CP_ACP, 0, s.data(), (int)s.size(), nullptr, 0);
	if (wlen > 0) {
		std::wstring w((size_t)wlen, L'\0');
		MultiByteToWideChar(CP_ACP, 0, s.data(), (int)s.size(), w.data(), wlen);
		return WideToUtf8(w);
	}
	return {};
}

// 一次性子进程执行并捕获 stdout / stderr（参数化版本，供 git 等短命命令使用）。
// 关键点与陷阱：
//  - lpCurrentDirectory 必须传 cwd，否则命令跑在宿主进程目录（构建产物目录），git 会认错仓库
//  - 两个管道都要持续消费：只读 stdout 而不管 stderr，子进程写满 stderr 缓冲区会阻塞
//  - 用 PeekNamedPipe 轮询而非阻塞 ReadFile：命令卡住时能到点强杀，不会永久挂起调用线程
//  - 输出必须过 ToValidUtf8：git 在中文环境可能吐 GBK，塞进 nlohmann JSON 会抛异常炸进程
ProcResult RunProcessCapture(const std::wstring& cmdLine, const std::wstring& cwd,
	int timeoutMs, size_t maxBytes) {
	ProcResult result;
	if (cmdLine.empty()) return result;

	SECURITY_ATTRIBUTES sa{};
	sa.nLength = sizeof(sa);
	sa.bInheritHandle = TRUE;

	HANDLE outRead = nullptr, outWrite = nullptr, errRead = nullptr, errWrite = nullptr;
	if (!CreatePipe(&outRead, &outWrite, &sa, 0)) return result;
	SetHandleInformation(outRead, HANDLE_FLAG_INHERIT, 0);
	if (!CreatePipe(&errRead, &errWrite, &sa, 0)) {
		CloseHandle(outRead); CloseHandle(outWrite);
		return result;
	}
	SetHandleInformation(errRead, HANDLE_FLAG_INHERIT, 0);

	HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);

	STARTUPINFOW si{};
	si.cb = sizeof(si);
	si.dwFlags = STARTF_USESTDHANDLES;
	si.hStdInput = nul;
	si.hStdOutput = outWrite;
	si.hStdError = errWrite;
	PROCESS_INFORMATION pi{};

	std::wstring cmdMutable = cmdLine; // CreateProcessW 可能改写缓冲区，必须用可写副本
	BOOL started = CreateProcessW(nullptr, cmdMutable.data(), nullptr, nullptr, TRUE,
		CREATE_NO_WINDOW, nullptr, cwd.empty() ? nullptr : cwd.c_str(), &si, &pi);
	CloseHandle(outWrite);
	CloseHandle(errWrite);
	if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
	if (!started) {
		CloseHandle(outRead);
		CloseHandle(errRead);
		return result;
	}

	auto drain = [&](HANDLE h, std::string& sink) {
		char chunk[8192];
		for (;;) {
			DWORD avail = 0;
			if (!PeekNamedPipe(h, nullptr, 0, nullptr, &avail, nullptr) || avail == 0) return;
			DWORD want = (DWORD)sizeof(chunk);
			if (avail < want) want = avail;
			if (sink.size() >= maxBytes) {
				// 到达上限后必须继续把管道读空并丢弃：不读的话子进程会因
				// 写满管道而阻塞，一直卡到超时被强杀 —— 表现为"大输出命令
				// 静默失败 + 白等十几秒"。
				result.truncated = true;
				DWORD n = 0;
				if (!ReadFile(h, chunk, want, &n, nullptr) || n == 0) return;
				continue;
			}
			size_t room = maxBytes - sink.size();
			if (room < want) want = (DWORD)room;
			DWORD n = 0;
			if (!ReadFile(h, chunk, want, &n, nullptr) || n == 0) return;
			sink.append(chunk, n);
		}
	};

	const ULONGLONG deadline = GetTickCount64() + (ULONGLONG)(timeoutMs > 0 ? timeoutMs : 10000);
	for (;;) {
		drain(outRead, result.out);
		drain(errRead, result.err);
		if (WaitForSingleObject(pi.hProcess, 20) == WAIT_OBJECT_0) break;
		if (GetTickCount64() >= deadline) {
			result.timedOut = true;
			TerminateProcess(pi.hProcess, 1);
			WaitForSingleObject(pi.hProcess, 1000);
			break;
		}
	}
	// 进程退出后管道里可能还有残余输出
	drain(outRead, result.out);
	drain(errRead, result.err);

	DWORD code = 0;
	if (GetExitCodeProcess(pi.hProcess, &code)) result.exitCode = (int)code;
	result.ok = !result.timedOut;
	CloseHandle(outRead);
	CloseHandle(errRead);
	CloseHandle(pi.hThread);
	CloseHandle(pi.hProcess);

	result.out = ToValidUtf8(result.out);
	result.err = ToValidUtf8(result.err);
	return result;
}