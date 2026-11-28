import assert from "node:assert/strict";
import path from "node:path";
import { pathToFileURL } from "node:url";

const extPath = pathToFileURL(path.resolve("resources/pi-approval-extension.js")).href;
const { default: register } = await import(extPath);

function setupExtension(mode) {
	const prev = process.env.PI_DESKTOP_APPROVAL;
	process.env.PI_DESKTOP_APPROVAL = mode;
	const handlers = {};
	const api = {
		on(name, fn) {
			handlers[name] = fn;
		},
	};
	try {
		register(api);
	} finally {
		if (prev === undefined) delete process.env.PI_DESKTOP_APPROVAL;
		else process.env.PI_DESKTOP_APPROVAL = prev;
	}
	return handlers;
}

// 1. off mode: no tool_call hook registered
{
	const h = setupExtension("off");
	assert.equal(h.tool_call, undefined, "off mode should not register tool_call");
}

// 2. writes mode: read allowed without prompt; write tools prompt & respect confirm result
{
	const h = setupExtension("writes");
	assert.equal(typeof h.tool_call, "function");

	let prompted = 0;
	const ctxAllow = {
		hasUI: true,
		ui: {
			async confirm() {
				prompted++;
				return true;
			},
		},
	};

	const readRes = await h.tool_call({ toolName: "read", input: { path: "a.txt" } }, ctxAllow);
	assert.equal(readRes, undefined);
	assert.equal(prompted, 0, "read tool should not prompt in writes mode");

	const editRes = await h.tool_call({ toolName: "edit", input: { path: "a.txt", edits: [{}, {}] } }, ctxAllow);
	assert.equal(editRes, undefined);
	assert.equal(prompted, 1, "edit tool should prompt in writes mode");

	const mcpReadOnly = await h.tool_call({
		toolName: "mcp_list",
		annotations: { readOnlyHint: true },
		input: {},
	}, ctxAllow);
	assert.equal(mcpReadOnly, undefined);
	assert.equal(prompted, 1, "readOnlyHint=true MCP tool should not prompt");

	const mcpMutate = await h.tool_call({
		toolName: "mcp_write",
		annotations: { readOnlyHint: false },
		input: { target: "x" },
	}, ctxAllow);
	assert.equal(mcpMutate, undefined);
	assert.equal(prompted, 2, "readOnlyHint=false MCP tool should prompt");

	const ctxDeny = {
		hasUI: true,
		ui: { async confirm() { return false; } },
	};
	const denied = await h.tool_call({ toolName: "bash", input: { command: "rm -rf ." } }, ctxDeny);
	assert.deepEqual(denied?.block, true);

	const noUi = await h.tool_call({ toolName: "write", input: { path: "b.txt", content: "hi" } }, { hasUI: false });
	assert.deepEqual(noUi?.block, true);
}

// 3. all mode: even read prompts
{
	const h = setupExtension("all");
	let lastMsg = "";
	const res = await h.tool_call(
		{ toolName: "read", input: { path: "secret.txt" } },
		{
			hasUI: true,
			ui: {
				async confirm(_title, msg) {
					lastMsg = msg;
					return false;
				},
			},
		},
	);
	assert.equal(res?.block, true);
	assert.match(lastMsg, /read/);
}

console.log("test_approval_ext: all assertions passed.");
