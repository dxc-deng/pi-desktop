// util.h — 通用工具： UTF 转换 / 已知文件夹 / 文件操作
#pragma once

#include <windows.h>
#include <shlobj.h>
#include <string>
#include <string_view>
#include <cstdint>

std::string WideToUtf8(std::wstring_view w);
std::wstring Utf8ToWide(std::string_view s);

// FOLDERID_* 目录（ 如 FOLDERID_Profile / FOLDERID_RoamingAppData / FOLDERID_LocalAppData）
std::wstring KnownFolder(REFKNOWNFOLDERID id);
std::wstring UserHome();
std::wstring AppDataRoaming();
std::wstring AppDataLocal();

std::wstring ExeDir();
std::wstring ResourcesDir(); // exeDir\\resources 或 exeDir\\..\\resources
std::wstring TrimTrailingSep(std::wstring path);
bool FileExists(const std::wstring& path);
bool DirExists(const std::wstring& path);
uint64_t FileMTimeMs(const std::wstring& path);
// 读取文件前 maxBytes 字节（ UTF-8 文本）
std::string ReadFilePrefix(const std::wstring& path, size_t maxBytes);
// 创建目录（ 递归）
bool EnsureDir(const std::wstring& path);
std::string ReadFileAll(const std::wstring& path);
std::string Base64Encode(const std::string& data);
// 写 UTF-8 文本文件
bool WriteTextFile(const std::wstring& path, const std::string& text);

// pi 会话根目录： PI_CODING_AGENT_SESSION_DIR 或 ~\.pi\agent\sessions
std::wstring PiSessionsRoot();
// 应用数据目录： %APPDATA%\pi Desktop
std::wstring AppDataDir();
// 解析 pi 可执行文件： PI_DESKTOP_PI_PATH > 配置指定路径 > PATH 查找
std::wstring ResolvePiPath(const std::wstring& configuredPath = L"");
// 构造可执行命令行（.cmd/.bat 自动通过 cmd.exe /d /c 启动）
std::wstring FormatExecutableCommand(const std::wstring& exePath, const std::wstring& args);
// 判断字节缓冲区是否包含 NUL（疑似二进制文件）
bool IsBinaryBytes(const std::string& data);
// 校验相对路径安全落在 root 目录内（拒绝盘符/绝对路径/..穿越/.git/符号链接）
bool ResolveSafeChildPath(const std::wstring& root, const std::string& relPath,
	std::wstring& fullOut, std::string& error);
// 系统 shell 打开路径/文件
bool ShellOpen(const std::wstring& path);

// 版本与诊断
std::string GetExeVersion();                          // 当前 exe 的版本资源
std::string GetPiVersion(const std::wstring& piPath); // 运行 pi --version，超时 3s
std::wstring LogFilePath();                           // %APPDATA%\pi Desktop\native-log.txt

// ---------------------------------------------------------------------------
// 一次性子进程执行并捕获输出
// 与 GetPiVersion 的区别：cwd / 超时 / 字节上限全部参数化，stdout 与 stderr
// 分开收集，输出经过 UTF-8 清洗（子进程可能吐 GBK/ANSI，直接塞进 nlohmann
// JSON 会抛 invalid UTF-8 byte）。
// ---------------------------------------------------------------------------
struct ProcResult {
	bool ok = false;    // 成功启动并正常退出（exitCode 可能是非 0，git diff 有差异时为 1）
	int exitCode = -1;
	std::string out;    // stdout（已清洗）
	std::string err;    // stderr（已清洗）
	bool timedOut = false;
	bool truncated = false; // 输出超过 maxBytes 被截断
};
ProcResult RunProcessCapture(const std::wstring& cmdLine, const std::wstring& cwd,
	int timeoutMs, size_t maxBytes);

// 把任意字节串转成合法 UTF-8：先按 UTF-8 验证，失败则按 ANSI(CP_ACP) 转码。
// 子进程输出（git 报错、系统工具中文提示）用得到。
std::string ToValidUtf8(const std::string& s);

// 诊断日志（ %APPDATA%\pi Desktop\native-log.txt， 追加）
void LogLine(const std::string& line);

// 简易字符串辅助
std::string ToLowerAscii(std::string s);
std::wstring ToLowerW(std::wstring s);
bool PathEqualsInsensitive(const std::wstring& a, const std::wstring& b);