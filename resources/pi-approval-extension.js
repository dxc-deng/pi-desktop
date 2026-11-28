/**
 * pi-approval-extension.js — pi Desktop 工具审批扩展
 *
 * 由宿主在非 "off" 审批模式下通过 `--extension` 注入，配合环境变量：
 *   PI_DESKTOP_APPROVAL=writes | all
 */

const WRITE_TOOLS = new Set([
	"edit",
	"write",
	"bash",
	"powershell",
	"str_replace_editor",
	"create",
	"insert",
	"apply_patch",
]);

function strField(input, keys) {
	if (!input || typeof input !== "object") return "";
	for (const k of keys) {
		if (typeof input[k] === "string" && input[k].trim()) return input[k].trim();
	}
	return "";
}

function truncateText(text, maxLen = 400) {
	const s = String(text || "").replace(/\r\n/g, "\n").trim();
	if (s.length <= maxLen) return s;
	return s.slice(0, maxLen) + "…";
}

function formatToolDetail(toolName, input) {
	const path = strField(input, ["path", "file", "file_path", "filename", "target_file"]);
	if (toolName === "edit" || toolName === "str_replace_editor") {
		const count = Array.isArray(input && input.edits) ? input.edits.length : 1;
		return `编辑：${path || "(未知文件)"} · ${count} 处`;
	}
	if (toolName === "write" || toolName === "create" || toolName === "insert") {
		const content = input && typeof input.content === "string" ? input.content : "";
		const lines = content ? content.split("\n").length : 0;
		return `写入：${path || "(未知文件)"}${lines ? `（${lines} 行）` : ""}`;
	}
	if (toolName === "bash" || toolName === "powershell") {
		const cmd = strField(input, ["command", "cmd", "script"]);
		return `命令：${truncateText(cmd || "(空命令)", 500)}`;
	}
	try {
		return truncateText(JSON.stringify(input || {}, null, 2), 500);
	} catch {
		return "(无参数详情)";
	}
}

function needsApproval(mode, event) {
	if (mode === "all") return true;
	if (mode !== "writes") return false;
	if (WRITE_TOOLS.has(event.toolName)) return true;
	// MCP 工具若显式声明为非只读，也纳入写操作审批
	if (event.annotations && event.annotations.readOnlyHint === false) return true;
	return false;
}

export default function (pi) {
	const mode = String(process.env.PI_DESKTOP_APPROVAL || "off").toLowerCase();
	if (mode !== "writes" && mode !== "all") return;

	pi.on("tool_call", async (event, ctx) => {
		if (!needsApproval(mode, event)) return undefined;

		if (!ctx.hasUI) {
			return { block: true, reason: "当前会话无交互审批界面，已拒绝执行" };
		}

		const detail = formatToolDetail(event.toolName, event.input);
		const message = `是否允许执行 ${event.toolName}？\n${detail}`;
		const confirmed = await ctx.ui.confirm("工具审批", message);
		if (!confirmed) {
			return { block: true, reason: "用户拒绝执行该工具" };
		}
		return undefined;
	});
}
