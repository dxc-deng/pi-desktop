/**
 * pi-shim.js — 在 WebView2 中实现与 Electron preload 同形的 window.pi API。
 * 桥协议（ 与宿主 bridge.cpp 对应）：
 *   → {id, method, params}
 *   ← {id, ok, data|error}           （ invoke 应答）
 *   ← {channel:"pi-session-event", data:{kind,payload}}  （ 事件推送）
 */
(() => {
	const pending = new Map();
	let seq = 1;
	const listeners = new Set();

	const post = (msg) => {
		if (window.chrome && window.chrome.webview) {
			window.chrome.webview.postMessage(JSON.stringify(msg));
		}
	};

	if (window.chrome && window.chrome.webview) {
		window.chrome.webview.addEventListener("message", (e) => {
			let msg;
			try {
				msg = typeof e.data === "string" ? JSON.parse(e.data) : e.data;
			} catch {
				return;
			}
			if (msg.id != null && (msg.ok !== undefined || msg.error !== undefined)) {
				const p = pending.get(msg.id);
				if (!p) return;
				pending.delete(msg.id);
				if (msg.ok) p.resolve(msg.data);
				else p.reject(new Error(msg.error || "bridge error"));
				return;
			}
			if (msg.channel === "pi-session-event") {
				for (const cb of listeners) {
					try {
						cb(msg.data);
					} catch (err) {
						console.error("[pi-shim] listener error", err);
					}
				}
			}
		});
	}

	const invoke = (method, params) =>
		new Promise((resolve, reject) => {
			const id = seq++;
			pending.set(id, { resolve, reject });
			post({ id, method, params: params ?? {} });
		});


	// 顶栏拖动 + 双击最大化（ WebView2 无标题窗口下手动实现）
	window.addEventListener("mousedown", (e) => {
		if (e.button !== 0 || !e.target || !e.target.closest) return;
		const topbar = e.target.closest("#topbar");
		if (!topbar) return;
		if (e.target.closest("button, input, select, .tb-menu, .title-icon")) return;
		if (e.detail === 2) {
			window.pi.windowControl("maximize");
			return;
		}
		window.pi.windowStartDrag();
	});

	window.pi = {
		startSession: (opts) => invoke("session:start", opts),
		stopSession: () => invoke("session:stop"),
		sessionInfo: () => invoke("session:info"),

		command: (cmd) => invoke("pi:command", cmd),
		sendRaw: (record) => invoke("pi:send-raw", { record }),

		onSessionEvent: (cb) => {
			listeners.add(cb);
			return () => listeners.delete(cb);
		},

pickFolder: () => invoke("dialog:pick-folder"),
			pickImages: () => invoke("dialog:pick-images"),
			pickPi: () => invoke("dialog:pick-pi"),
			pickExportPath: (defaultName) => invoke("dialog:pick-export", { defaultName }),
listSessions: (projectCwd) => invoke("sessions:list", { projectCwd }),
			listFiles: () => invoke("files:list", {}),
			deleteSession: (file) => invoke("sessions:delete", { file }),

			getRecents: () => invoke("recents:get"),
			touchRecent: (p) => invoke("recents:touch", { path: p }),
			removeRecent: (p) => invoke("recents:remove", { path: p }),

		getPiPath: () => invoke("app:get-pi-path"),
		getPiPathConfig: () => invoke("config:get-pi-path"),
		setPiPath: (path) => invoke("config:set-pi-path", { path: path || "" }),
			getAppVersion: () => invoke("app:version", {}),
			getPiVersion: () => invoke("app:pi-version", {}),
			getLogPath: () => invoke("app:log-path", {}),
			openLog: () => invoke("app:open-log", {}),
		getSessionsRoot: () => invoke("app:sessions-root"),
		getHomeDir: () => invoke("app:home-dir"),
		openPath: (p) => invoke("app:open-path", { path: p }),
		openFileDir: (p, cwd) => invoke("app:open-file-dir", { path: p, cwd }),
		openExternal: (url) => invoke("app:open-external", { url }),
		openPiConfig: () => invoke("app:open-pi-config"),

		windowControl: (action) => invoke("window:control", { action }),
		getApprovalMode: () => invoke("config:get-approval", {}),
		setApprovalMode: (mode) => invoke("config:set-approval", { mode }),
		windowStartDrag: () => invoke("window:start-drag", {}),

		filesTree: (maxDepth, cwd, relDir) => invoke("files:tree", relDir ? { maxDepth, cwd, relDir } : { maxDepth, cwd }),
		filesRead: (path, cwd) => invoke("files:read", { path, cwd }),
		filesWatch: (on, cwd) => invoke("files:watch", { on: !!on, cwd }),

		gitStatus: () => invoke("git:status", {}),
		gitDiff: (file, staged) => invoke("git:diff", { file, staged: !!staged }),
		gitDiscard: (file, staged, origPath) => invoke("git:discard", { file, staged: !!staged, origPath }),
	};
})();