// bridge_contract.h — WebMessage IPC 契约（单一事实源）
// 所有 renderer → 宿主的方法与参数要求集中在这里；bridge.cpp 在分发前统一校验。
#pragma once

#include <nlohmann/json.hpp>
#include <cstddef>
#include <iterator>
#include <string>

namespace ipc {

enum class ParamType { String, Object, Number, Boolean };

struct ParamSpec {
	const char* name;
	ParamType type;
	bool required;
};

struct MethodSpec {
	const char* name;
	const ParamSpec* params;
	size_t count;
};

inline const char* TypeName(ParamType t) {
	switch (t) {
		case ParamType::String: return "string";
		case ParamType::Object: return "object";
		case ParamType::Number: return "number";
		case ParamType::Boolean: return "boolean";
	}
	return "?";
}

inline bool TypeMatches(const nlohmann::json& v, ParamType t) {
	switch (t) {
		case ParamType::String: return v.is_string();
		case ParamType::Object: return v.is_object();
		case ParamType::Number: return v.is_number();
		case ParamType::Boolean: return v.is_boolean();
	}
	return false;
}

inline const MethodSpec* FindMethod(const std::string& name) {
	static const ParamSpec kSessionStart[] = { {"cwd", ParamType::String, true}, {"sessionPath", ParamType::String, false} };
	static const ParamSpec kPiCommand[] = { {"type", ParamType::String, true}, {"timeoutMs", ParamType::Number, false} };
	static const ParamSpec kPiSendRaw[] = { {"record", ParamType::Object, true} };
	static const ParamSpec kSessionsList[] = { {"projectCwd", ParamType::String, false} };
	static const ParamSpec kSessionsDelete[] = { {"file", ParamType::String, true} };
	static const ParamSpec kRecentsPath[] = { {"path", ParamType::String, true} };
	static const ParamSpec kDialogPickExport[] = { {"defaultName", ParamType::String, false} };
	static const ParamSpec kAppOpenPath[] = { {"path", ParamType::String, true} };
	static const ParamSpec kAppOpenExternal[] = { {"url", ParamType::String, true} };
	static const ParamSpec kSetApproval[] = { {"mode", ParamType::String, true} };
	static const ParamSpec kSetPiPath[] = { {"path", ParamType::String, false} };
	static const ParamSpec kWindowControl[] = { {"action", ParamType::String, true} };
	static const ParamSpec kGitDiff[] = { {"file", ParamType::String, false}, {"staged", ParamType::Boolean, false} };
	static const ParamSpec kGitDiscard[] = { {"file", ParamType::String, true}, {"staged", ParamType::Boolean, false}, {"origPath", ParamType::String, false} };
	static const ParamSpec kFilesTree[] = { {"maxDepth", ParamType::Number, false}, {"cwd", ParamType::String, false}, {"relDir", ParamType::String, false} };
	static const ParamSpec kFilesRead[] = { {"path", ParamType::String, true}, {"cwd", ParamType::String, false} };
	static const ParamSpec kFilesWatch[] = { {"on", ParamType::Boolean, true}, {"cwd", ParamType::String, false} };
	static const ParamSpec kAppOpenFileDir[] = { {"path", ParamType::String, true}, {"cwd", ParamType::String, false} };

	static const MethodSpec kMethods[] = {
		{ "session:start", kSessionStart, std::size(kSessionStart) },
		{ "session:stop", nullptr, 0 },
		{ "session:info", nullptr, 0 },
		{ "pi:command", kPiCommand, std::size(kPiCommand) },
		{ "pi:send-raw", kPiSendRaw, std::size(kPiSendRaw) },
		{ "dialog:pick-folder", nullptr, 0 },
		{ "dialog:pick-images", nullptr, 0 },
		{ "dialog:pick-export", kDialogPickExport, std::size(kDialogPickExport) },
		{ "dialog:pick-pi", nullptr, 0 },
		{ "sessions:list", kSessionsList, std::size(kSessionsList) },
		{ "sessions:delete", kSessionsDelete, std::size(kSessionsDelete) },
		{ "files:list", nullptr, 0 },
		{ "recents:get", nullptr, 0 },
		{ "recents:remove", kRecentsPath, std::size(kRecentsPath) },
		{ "recents:touch", kRecentsPath, std::size(kRecentsPath) },
		{ "app:get-pi-path", nullptr, 0 },
		{ "app:home-dir", nullptr, 0 },
		{ "app:sessions-root", nullptr, 0 },
		{ "app:version", nullptr, 0 },
		{ "app:pi-version", nullptr, 0 },
		{ "app:log-path", nullptr, 0 },
		{ "app:open-log", nullptr, 0 },
		{ "app:open-path", kAppOpenPath, std::size(kAppOpenPath) },
		{ "app:open-file-dir", kAppOpenFileDir, std::size(kAppOpenFileDir) },
		{ "app:open-external", kAppOpenExternal, std::size(kAppOpenExternal) },
		{ "app:open-pi-config", nullptr, 0 },
		{ "config:get-approval", nullptr, 0 },
		{ "config:set-approval", kSetApproval, std::size(kSetApproval) },
		{ "config:get-pi-path", nullptr, 0 },
		{ "config:set-pi-path", kSetPiPath, std::size(kSetPiPath) },
		{ "window:control", kWindowControl, std::size(kWindowControl) },
		{ "window:start-drag", nullptr, 0 },
		{ "git:status", nullptr, 0 },
		{ "git:diff", kGitDiff, std::size(kGitDiff) },
		{ "git:discard", kGitDiscard, std::size(kGitDiscard) },
		{ "files:tree", kFilesTree, std::size(kFilesTree) },
		{ "files:read", kFilesRead, std::size(kFilesRead) },
		{ "files:watch", kFilesWatch, std::size(kFilesWatch) },
	};

	for (const auto& m : kMethods) {
		if (name == m.name) return &m;
	}
	return nullptr;
}

inline bool Validate(const std::string& method, const nlohmann::json& params, std::string& error) {
	const MethodSpec* spec = FindMethod(method);
	if (!spec) {
		error = "未知方法: " + method;
		return false;
	}
	for (size_t i = 0; i < spec->count; ++i) {
		const ParamSpec& p = spec->params[i];
		auto it = params.find(p.name);
		bool missing = (it == params.end() || it->is_null());
		if (missing) {
			if (p.required) {
				error = std::string("参数缺失: ") + p.name;
				return false;
			}
			continue;
		}
		if (!TypeMatches(*it, p.type)) {
			error = std::string("参数类型错误: ") + p.name + "（应为 " + TypeName(p.type) + "）";
			return false;
		}
		if (p.required && p.type == ParamType::String && it->get<std::string>().empty()) {
			error = std::string("参数不能为空: ") + p.name;
			return false;
		}
	}
	return true;
}

} // namespace ipc