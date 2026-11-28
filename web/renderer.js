/**
 * renderer.js — 聊天界面逻辑。
 *
 * 数据流：pi 事件流 → handleEvent() 增量渲染 DOM；
 * 会话启动时用 get_state/get_messages 重建历史。
 */

/* global marked, DOMPurify, hljs */

"use strict";

const $ = (sel) => document.querySelector(sel);

/* 内联 SVG 线条图标（统一 1.5–1.8 描边，替代 emoji） */
const ICON_THINK = '<svg class="think-icon" viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linejoin="round"><path d="M3 3.5h10v7H8l-3 3v-3H3v-7z"/></svg>';
const ICON_SEND = '<svg viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><path d="M8 13V3M3.5 7.5L8 3l4.5 4.5"/></svg>';
const ICON_STOP = '<svg viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.6"><rect x="4.5" y="4.5" width="7" height="7" rx="1"/></svg>';
const ICON_FOLDER = '<svg viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.6" stroke-linejoin="round"><path d="M2 4.5h4l1.6 2H14v6H2v-8z"/></svg>';
const ICON_COPY = '<svg viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linejoin="round"><rect x="5.5" y="5.5" width="8" height="8" rx="1.2"/><path d="M10.5 5.5V3.7a1.2 1.2 0 0 0-1.2-1.2H3.7a1.2 1.2 0 0 0-1.2 1.2v5.6a1.2 1.2 0 0 0 1.2 1.2h1.8"/></svg>';
const ICON_CHECK = '<svg viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.7" stroke-linecap="round" stroke-linejoin="round"><path d="M3.2 8.6l3.2 3.2 6.4-7.2"/></svg>';
const ICON_FORK = '<svg viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.6" stroke-linecap="round" stroke-linejoin="round"><circle cx="4.5" cy="3.5" r="1.5"/><circle cx="4.5" cy="12.5" r="1.5"/><circle cx="11.5" cy="6.5" r="1.5"/><path d="M4.5 5v6M4.5 7.5c0-1 2.2-1 5.5-1"/></svg>';
// 思考块折叠箭头
const ICON_CHEV = '<svg class="chev" viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M6 3.5L10.5 8 6 12.5"/></svg>';
// 欢迎屏的 π 标记（与 assets/logo.svg 同形，反白用于墨色方块）
const ICON_PI_MARK = '<svg viewBox="0 0 64 64" fill="#fff"><path d="M15.7 15.7h24.4v16.3h-8.1v8.2H23.8v8.1h-8.1V15.7zm8.1 8.1v8.2h8.2v-8.2h-8.2z"/><path d="M40.1 32h8.2v16.3h-8.2V32z"/></svg>';

const els = {
	chat: $("#chat"),
	banner: $("#banner"),
	bannerText: $("#banner-text"),
	bootOverlay: $("#boot-overlay"),
	bootText: $("#boot-text"),
	btnBannerRestart: $("#btn-banner-restart"),
	btnBannerClose: $("#btn-banner-close"),
	sessionName: $("#session-name"),
	queueBar: $("#queue-bar"),
	attachments: $("#attachments"),
	queueItems: $("#queue-items"),
	widgetAbove: $("#widget-above"),
	widgetBelow: $("#widget-below"),
	input: $("#input"),
	cmdPopup: $("#cmd-popup"),
	filePopup: $("#file-popup"),
	sendMode: $("#send-mode"),
	btnSend: $("#btn-send"),
	btnAttach: $("#btn-attach"),
	ctxRing: $("#ctx-ring"),
	ctxRingText: $("#ctx-ring-text"),
	modelPill: $("#model-pill"),
	modelPillName: $("#model-pill-name"),
	modelPillThinking: $("#model-pill-thinking"),
	modelMenu: $("#model-menu"),
	mmModels: $("#mm-models"),
	mmSub: $("#mm-sub"),
	mmSearch: $("#mm-search"),
	streamDot: $("#stream-dot"),
	btnNewChat: $("#btn-new-chat"),
	btnPickFolder: $("#btn-pick-folder"),
	topbarFolder: $("#topbar-folder"),
	ctxMenu: $("#ctx-menu"),
	btnSettings: $("#btn-settings"),
	settingsMenu: $("#settings-menu"),
	setAutoCompact: $("#set-auto-compact"),
	setSteerMode: $("#set-steer-mode"),
	setFollowMode: $("#set-follow-mode"),
	setApprovalMode: $("#set-approval-mode"),
	setThemeMode: $("#set-theme-mode"),
	setPiPath: $("#set-pi-path"),
	btnPickPi: $("#btn-pick-pi"),
	btnResetPi: $("#btn-reset-pi"),
	setAppVersion: $("#set-app-version"),
	setSessionsDir: $("#set-sessions-dir"),
	btnOpenConfig: $("#btn-open-config"),
	btnOpenSession: $("#btn-open-session"),
	btnOpenLog: $("#btn-open-log"),
	btnCopyDiagnostics: $("#btn-copy-diagnostics"),
	titleMirror: $("#title-mirror"),
	btnTitleMenu: $("#btn-title-menu"),
	titleMenu: $("#title-menu"),
	tmNewChat: $("#tm-new-chat"),
	tmFork: $("#tm-fork"),
	tmRename: $("#tm-rename"),
	tmExport: $("#tm-export"),
	tmOpenSessionDir: $("#tm-open-session-dir"),
	tmOpenConfig: $("#tm-open-config"),
	btnToggleSidebar: $("#btn-toggle-sidebar"),
	winMin: $("#win-min"),
	winMax: $("#win-max"),
	winClose: $("#win-close"),
	recentsList: $("#recents-list"),
	sessionsList: $("#sessions-list"),
	usageStats: $("#usage-stats"),
	extStatus: $("#ext-status"),
	toastContainer: $("#toast-container"),
	modalOverlay: $("#modal-overlay"),
	modalTitle: $("#modal-title"),
	modalMessage: $("#modal-message"),
	modalOptions: $("#modal-options"),
	modalInput: $("#modal-input"),
	modalActions: $("#modal-actions"),
	// 审查视图
	btnDiffView: $("#btn-diff-view"),
	diffView: $("#diff-view"),
	dvBranch: $("#dv-branch"),
	dvSummary: $("#dv-summary"),
	dvFiles: $("#dv-files"),
	dvPane: $("#dv-pane"),
	dvRefresh: $("#dv-refresh"),
	dvOnlySession: $("#dv-only-session"),
	composerBox: $("#composer-box"),
	bashBadge: $("#bash-badge"),
	composer: $("#composer"),
	statusbar: $("#statusbar"),
	// 命令面板
	paletteOverlay: $("#palette-overlay"),
	palSearch: $("#pal-search"),
	palList: $("#pal-list"),
	palScope: $("#pal-scope"),
	// 文件树
	btnTreeView: $("#btn-tree-view"),
	treeView: $("#tree-view"),
	tvTitle: $("#tv-title"),
	tvNodes: $("#tv-nodes"),
	tvRefresh: $("#tv-refresh"),
	tvPreview: $("#tv-preview"),
	tvPreviewPath: $("#tv-preview-path"),
	tvPreviewBody: $("#tv-preview-body"),
	tvPreviewQuote: $("#tv-preview-quote"),
	tvPreviewClose: $("#tv-preview-close"),
};

const S = {
	cwd: null,
	sessionMeta: null, // { cwd, sessionPath }
	sessionFile: null,
	streaming: false,
	bashRunning: false,
	liveBash: null, // { el, outEl, stopBtn, command, buf }
	compacting: false,
	compactSeq: 0,
	retrying: false,
	switchingSession: false,
	forkMessages: [], // [{ entryId, text }]
	model: null, // { provider, id, name, ... }
	models: [],
	thinkingLevels: [],
	lastUsage: null, // 最近一次 assistant 消息的 usage（ 算缓存命中率）
	firstUserText: null, // 首条用户消息（ 未命名会话的标题来源）
	explicitName: "", // 用户显式设置的会话名（ 空串 = 未命名）
	commands: [],
	piPath: "",
	piPathConfigured: "",
	piVersion: "",
	appVersion: "",
	logPath: "",
	homeDir: "",
	sessionsRoot: "",
	themeMode: "auto",
	settings: { autoCompaction: true, steeringMode: "one-at-a-time", followUpMode: "one-at-a-time" },
	approvalMode: "off",
	queue: { steering: [], followUp: [] },
	attachments: [], // 待发送图片 [{mime,data,name}]
	extStatuses: new Map(), // statusKey -> text
	extWidgets: new Map(), // widgetKey -> { lines, placement }
	live: null, // 正在流式的助手消息渲染状态
	toolCards: new Map(), // toolCallId -> card（当前流式回合）
	commandsCache: [],
	cmdHighlight: -1,
	mmFilter: "",
	mmHighlight: 0,
	files: null, // 当前项目文件缓存（ @ 提及与命令面板共用）
	filesAt: 0,
	filesCwd: null, // 缓存属于哪个项目：只按时间失效会让切项目后拿到旧列表
	filesLoading: false,
	sessionFiles: new Set(), // 本会话被 edit/write 指到的文件（相对项目根，POSIX 分隔符）
	diffView: false, // 当前是否在审查视图
	diffData: null, // { isRepo, root, branch, files }
	diffOpen: new Set(), // 已展开的文件路径
	diffOnlySession: false,
	treeData: null, // { isRepo, root, nodes }
	treeOpen: new Set(), // 已展开的目录路径
	treePreviewPath: null, // 文件树右侧当前预览的相对路径
	watchOn: false, // 目录监听是否已启动
	watchRoot: null, // 监听中的目录（用于切换项目时重启监听）
	fileMatches: [],
	fileHighlight: 0,
	mentionCtx: null,
	connect: { status: "idle", seq: 0, retry: 0 },
};

marked.setOptions({ gfm: true, breaks: true });

// ---------------------------------------------------------------------------
// 小工具
// ---------------------------------------------------------------------------

function md(text) {
	try {
		return DOMPurify.sanitize(marked.parse(text || ""));
	} catch {
		return escapeHtml(text || "");
	}
}

function escapeHtml(s) {
	return String(s ?? "")
		.replace(/&/g, "&amp;")
		.replace(/</g, "&lt;")
		.replace(/>/g, "&gt;")
		.replace(/"/g, "&quot;")
		.replace(/'/g, "&#39;");
}

function fmtTokens(n) {
	if (n == null) return "0";
	if (n >= 1000000) return `${Math.round(n / 1000000)}M`; // ≥1M： M， 无小数
	if (n >= 1000) return `${Math.round(n / 1000)}k`;
	return `${(n / 1000).toFixed(1).replace(/\.0$/, "")}k`; // 最低单位 k
}

/** 用户目录替换为 ~（ 与 pi TUI 的 footer 一致）。 */
function tildify(p) {
	if (!p) return p;
	const home = S.homeDir;
	if (!home) return p;
	// 归一化后按"目录边界"判断前缀，避免 C:\Users\aliceabc 被误判为 home 下的路径
	const norm = (s) => s.replace(/\//g, "\\").replace(/\\+$/, "").toLowerCase();
	const nh = norm(home);
	const np = norm(p);
	if (np !== nh && !np.startsWith(nh + "\\")) return p;
	const rest = p.slice(home.length).replace(/^[\\/]+/, "");
	return rest ? "~\\" + rest : "~";
}

function basename(p) {
	return p ? p.split(/[\\/]/).filter(Boolean).pop() || p : p;
}

/** 路径比较用归一化： 统一分隔符、 去尾部斜杠、 忽略大小写。 */
function normPath(p) {
	return (p || "").replace(/\\/g, "/").replace(/\/+$/, "").toLowerCase();
}

const MIN_PI_VERSION = [1, 6, 0];

function versionTuple(v) {
	const m = /(\d+)\.(\d+)\.(\d+)/.exec(v || "");
	return m ? [Number(m[1]), Number(m[2]), Number(m[3])] : null;
}

function versionLess(a, b) {
	for (let i = 0; i < 3; i++) {
		if (a[i] !== b[i]) return a[i] < b[i];
	}
	return false;
}

function checkPiVersion() {
	const v = versionTuple(S.piVersion);
	if (v && versionLess(v, MIN_PI_VERSION)) {
		toast(`pi ${S.piVersion} 低于已验证版本 1.6.0，部分功能可能异常`, "warning", 9000);
	}
}

function relTime(ms) {
	const d = new Date(ms);
	const now = new Date();
	const sameDay = d.toDateString() === now.toDateString();
	const hm = `${String(d.getHours()).padStart(2, "0")}:${String(d.getMinutes()).padStart(2, "0")}`;
	if (sameDay) return `今天 ${hm}`;
	const yesterday = new Date(now);
	yesterday.setDate(now.getDate() - 1);
	if (d.toDateString() === yesterday.toDateString()) return `昨天 ${hm}`;
	return `${d.getMonth() + 1}/${d.getDate()} ${hm}`;
}

/** 内容块数组里拼接纯文本（用于工具结果、通知等）。 */
function blocksToText(content) {
	if (typeof content === "string") return content;
	if (!Array.isArray(content)) return "";
	return content
		.map((b) => (b.type === "text" ? b.text : b.type === "image" ? "[图片]" : ""))
		.join("\n");
}

/** 工具参数的一行摘要。 */
function argsSummary(toolName, args) {
	try {
		if (!args) return "";
		const key = ["path", "file", "command", "pattern", "query", "glob", "content"].find((k) => args[k]);
		const val = key ? String(args[key]) : JSON.stringify(args);
		return val.replace(/\s+/g, " ").slice(0, 140);
	} catch {
		return "";
	}
}

function isNearBottom() {
	return els.chat.scrollHeight - els.chat.scrollTop - els.chat.clientHeight < 120;
}

function scrollBottom(force) {
	if (force || isNearBottom()) els.chat.scrollTop = els.chat.scrollHeight;
}

// 链接治理：应用内绝不发生顶层导航（否则整个界面会被外部页面替换，且没有返回入口）。
// http(s) 交给系统默认浏览器；其余非页内锚点一律拦截（宿主侧 NavigationStarting 另有兑底）。
document.addEventListener("click", (e) => {
	if (e.button !== 0 || e.defaultPrevented) return;
	const a = e.target && e.target.closest ? e.target.closest("a[href]") : null;
	if (!a) return;
	const href = a.getAttribute("href") || "";
	if (href.startsWith("#")) return; // 页内锚点
	e.preventDefault();
	if (/^https?:\/\//i.test(href)) {
		window.pi.openExternal(href)
			.then((err) => err && toast(`打开链接失败：${err}`, "error"))
			.catch(() => {});
	}
});

// ---------------------------------------------------------------------------
// Toast / Modal / 状态栏
// ---------------------------------------------------------------------------

function toast(message, kind = "info", ms = 4500) {
	const el = document.createElement("div");
	el.className = `toast ${kind}`;
	el.textContent = message;
	els.toastContainer.appendChild(el);
	setTimeout(() => el.remove(), ms);
}

let modalResolve = null;
const modalQueue = []; // 模态框串行化：并发请求（如工具审批撞上扩展弹窗）排队展示，避免后到的覆盖先到的、先到的永远收不到应答

/**
 * 弹模态框。opts: { title, message?, options?: string[], input?: {prefill?, multiline?}, cancel? }
 * resolve: { value } / { confirmed } / { cancelled: true }
 */
function showModal(opts) {
	if (modalResolve) {
		return new Promise((resolve) => modalQueue.push({ opts, resolve }));
	}
	return openModal(opts);
}

function openModal(opts) {
	return new Promise((resolve) => {
		modalResolve = resolve;
		els.modalTitle.textContent = opts.title || "";

		// 审批详情：扩展通过 ctx.ui.confirm 只给一段字符串
		// （"是否允许执行 edit？\n编辑：path · 1 处"）。仅当这条消息确实是
		// 审批询问时才按首个换行拆成标题行 + 等宽详情块，其他扩展的多行
		// message 保持原样（避免误伤）。
		const raw = opts.message || "";
		const isApproval = /^是否允许执行\s/.test(raw);
		const nl = isApproval ? raw.indexOf("\n") : -1;
		const headLine = nl >= 0 ? raw.slice(0, nl) : raw;
		const detail = nl >= 0 ? raw.slice(nl + 1) : "";
		els.modalMessage.hidden = !headLine;
		els.modalMessage.textContent = headLine;

		let detailEl = els.modalOverlay.querySelector(".modal-detail");
		if (detail) {
			if (!detailEl) {
				detailEl = document.createElement("div");
				detailEl.className = "modal-detail";
				els.modalMessage.insertAdjacentElement("afterend", detailEl);
			}
			detailEl.textContent = detail;
			detailEl.hidden = false;
		} else if (detailEl) {
			detailEl.hidden = true;
			detailEl.textContent = "";
		}

		// 副标题：从 "是否允许执行 X？" 里取出工具名
		const subEl = els.modalOverlay.querySelector(".modal-sub");
		if (subEl) {
			const m = isApproval ? /是否允许执行\s+([^\s？?]+)/.exec(raw) : null;
			subEl.textContent = m ? `tool: ${m[1]}` : "";
			subEl.hidden = !m;
		}

		els.modalOptions.innerHTML = "";
		els.modalOptions.classList.toggle("left-align", !!opts.optionsAlignLeft);
		els.modalActions.innerHTML = "";
		els.modalInput.hidden = true;

		if (opts.options) {
			els.modalInput.hidden = true;
			for (const opt of opts.options) {
				const btn = document.createElement("button");
				btn.className = "btn";
				const label = typeof opt === "string" ? opt : opt.label;
				const value = typeof opt === "string" ? opt : opt.value;
				btn.textContent = label;
				btn.onclick = () => closeModal({ value });
				els.modalOptions.appendChild(btn);
			}
		} else if (opts.input) {
			els.modalInput.hidden = false;
			els.modalInput.value = opts.input.prefill || "";
		} else {
			els.modalInput.hidden = true;
		}

		const mk = (label, cls, val) => {
			const btn = document.createElement("button");
			btn.className = `btn ${cls}`;
			btn.textContent = label;
			btn.onclick = () => closeModal(val);
			els.modalActions.appendChild(btn);
			return btn;
		};
		// 按钮顺序是测试契约：[确定, 取消]（p1c 按 DOM 索引 0/1 判语义）。
		// 快捷键提示插在最前面，不参与按钮索引。
		if (opts.input || !opts.options) {
			const hint = document.createElement("span");
			hint.className = "modal-hint";
			hint.textContent = opts.input ? "Enter 确定 · Esc 取消" : "Enter 允许 · Esc 拒绝";
			els.modalActions.appendChild(hint);
		}
		let primaryBtn = null;
		if (opts.input) {
			primaryBtn = mk("确定", "btn-primary", null); // value 从输入框取
			mk("取消", "", { cancelled: true });
		} else if (!opts.options) {
			primaryBtn = mk("确定", "btn-primary", { confirmed: true });
			mk("取消", "", { cancelled: true });
		} else {
			mk("取消", "", { cancelled: true });
		}

		els.modalOverlay.hidden = false;
		if (opts.input) {
			els.modalInput.focus();
			els.modalInput.select();
		} else if (!opts.options && primaryBtn) {
			primaryBtn.focus();
		}
	});

	function closeModal(val) {
		settleModal(opts.input && val === null ? { value: els.modalInput.value } : val);
	}
}

/** 收尾当前模态框并放行队列中的下一个。 */
function settleModal(val) {
	const r = modalResolve;
	modalResolve = null;
	if (!r) return;
	els.modalOverlay.hidden = true;
	r(val);
	const next = modalQueue.shift();
	if (next) next.resolve(openModal(next.opts));
}

// 点击遮罩/Escape 关闭 = 取消
els.modalOverlay.addEventListener("click", (e) => {
	if (e.target === els.modalOverlay && modalResolve) {
		settleModal({ cancelled: true });
	}
});
document.addEventListener("keydown", (e) => {
	if (e.key === "Escape" && !els.modalOverlay.hidden && modalResolve) {
		settleModal({ cancelled: true });
	}
});
// 输入框回车提交
els.modalInput.addEventListener("keydown", (e) => {
	if (e.key === "Enter" && !e.shiftKey && modalResolve) {
		e.preventDefault();
		settleModal({ value: els.modalInput.value });
	}
});

function renderExtStatus() {
	const parts = [...S.extStatuses.values()].filter(Boolean);
	els.extStatus.textContent = parts.join("  ·  ");
}

function renderExtWidgets() {
	const above = [];
	const below = [];
	for (const w of S.extWidgets.values()) {
		const target = (w.placement === "belowEditor" ? below : above);
		target.push(w);
	}
	const fill = (container, list) => {
		container.innerHTML = "";
		for (const w of list) {
			const el = document.createElement("div");
			el.className = "ext-widget";
			el.textContent = (w.lines || []).join("\n");
			container.appendChild(el);
		}
	};
	fill(els.widgetAbove, above);
	fill(els.widgetBelow, below);
}

// ---------------------------------------------------------------------------
// 聊天区渲染（静态/重建）
// ---------------------------------------------------------------------------

function clearChat() {
	els.chat.innerHTML = "";
	if (typeof lazyHljsObserver !== "undefined" && lazyHljsObserver) {
		lazyHljsObserver.disconnect();
	}
	S.live = null;
	S.liveBash = null;
	S.bashRunning = false;
	S.forkMessages = [];
	S.toolCards = new Map();
	// 本会话改动文件集合与新会话同生命周期。注意语义边界：
	// 只能记录"被 edit/write 显式指到的文件"；bash 里的 sed/rm 等无法识别。
	S.sessionFiles = new Set();
	// 视图的展开状态也随项目/会话重置：不同项目里同名目录（如 src）不该继承展开态
	S.treeOpen = new Set();
	S.diffOpen = new Set();
	S.treeData = null;
	S.diffData = null;
	if (typeof closeTreePreview === "function") closeTreePreview();
	// 切换项目时打破刷新合并：旧项目的在途请求可能长时间不返回或返回旧数据
	S.treeInFlight = false;
	S.treeQueued = false;
	S.diffSeq = (S.diffSeq || 0) + 1;
	S.diffPaneSeq = (S.diffPaneSeq || 0) + 1;
	updateComposer();
}

// ---------------------------------------------------------------------------
// 主题切换（自动 / 浅色 / 深色）
// ---------------------------------------------------------------------------

const themeMedia = typeof window.matchMedia === "function"
	? window.matchMedia("(prefers-color-scheme: dark)")
	: null;

function applyTheme(mode) {
	const valid = mode === "light" || mode === "dark" ? mode : "auto";
	S.themeMode = valid;
	const dark = valid === "dark" || (valid === "auto" && !!(themeMedia && themeMedia.matches));
	document.documentElement.dataset.theme = valid;
	document.documentElement.dataset.resolvedTheme = dark ? "dark" : "light";
	if (els.setThemeMode) {
		els.setThemeMode.querySelectorAll("button[data-v]").forEach((b) => {
			b.classList.toggle("on", b.dataset.v === valid);
		});
	}
}

if (themeMedia && typeof themeMedia.addEventListener === "function") {
	themeMedia.addEventListener("change", () => {
		if (S.themeMode === "auto") applyTheme("auto");
	});
}
applyTheme(localStorage.getItem("pi-theme") || "auto");

// ---------------------------------------------------------------------------
// 审查视图
// ---------------------------------------------------------------------------

/** 项目文件列表缓存是否可用。
 *  除了 30 秒时效，还要求缓存属于当前项目 —— 只按时间失效的话，
 *  切项目后 30 秒内 @ 补全会拿到上一个项目的文件（表现为路径前缀错、
 *  过滤结果为空）。 */
function filesCacheValid() {
	return S.files !== null
		&& Date.now() - S.filesAt <= 30000
		&& S.filesCwd === S.cwd;
}

/** 拉取项目文件列表（@ 提及与命令面板共用）。 */
function loadProjectFiles(onDone) {
	if (S.filesLoading) return;
	S.filesLoading = true;
	const forCwd = S.cwd;
	window.pi.listFiles()
		.then((list) => {
			// 期间切了项目就丢弃：这份列表属于旧 cwd
			if (forCwd !== S.cwd) return;
			S.files = Array.isArray(list) ? list : [];
			S.filesAt = Date.now();
			S.filesCwd = forCwd;
		})
		.catch(() => {
			if (forCwd !== S.cwd) return;
			S.files = [];
			S.filesAt = Date.now();
			S.filesCwd = forCwd;
		})
		.finally(() => {
			S.filesLoading = false;
			if (onDone) onDone();
		});
}
/** 会被视为"改动文件"的工具。bash 里的 sed/rm 无法从参数还原，所以不在列。 */
const TOUCH_TOOLS = new Set(["edit", "write", "str_replace_editor", "create", "insert", "apply_patch"]);


/** 记录"本会话碰过的文件"。renderAssistantFinal 与 toolcall_end 都会调，Set 天然幂等。
 *  存未归一化的原始路径：采集时 S.diffData 可能还没拿到（没打开过 diff 视图），
 *  归一化要等 git root 已知，放到比较时做（pathsMatch）。 */
function noteTouchedFile(toolName, args) {
	if (!TOUCH_TOOLS.has(toolName)) return;
	if (!args || typeof args !== "object") return;
	const raw = args.path || args.file || args.file_path || args.filename || args.target_file;
	if (typeof raw !== "string" || !raw.trim()) return;
	S.sessionFiles.add(raw.trim().replace(/\\/g, "/"));
}

/** 判断会话里记录的路径是否等于 git 给出的仓库相对路径。
 *  会话侧可能是绝对路径或项目根相对路径，git 侧一律是仓库根相对路径。 */
function pathsMatch(sessionPath, gitRelPath, repoRoot) {
	let p = String(sessionPath).replace(/\\/g, "/");
	const rel = String(gitRelPath).replace(/\\/g, "/").toLowerCase();
	// 逐个基准尝试剥离前缀
	const bases = [];
	if (repoRoot) bases.push(repoRoot);
	if (S.diffData && S.diffData.root) bases.push(S.diffData.root);
	if (S.cwd) bases.push(S.cwd);
	for (const b of bases) {
		const base = String(b).replace(/\\/g, "/").replace(/\/+$/, "");
		const lower = p.toLowerCase();
		if (lower.startsWith(base.toLowerCase() + "/")) {
			p = p.slice(base.length + 1);
			break;
		}
	}
	while (p.startsWith("./")) p = p.slice(2);
	return p.replace(/\/+$/, "").toLowerCase() === rel;
}

/** 主区视图切换：chat / diff / tree 三者互斥。
 *  单一入口，避免各处分别改 hidden 导致状态打架。 */
function setView(name) {
	closeCtxMenu();
	const view = ["chat", "diff", "tree"].includes(name) ? name : "chat";
	S.diffView = view === "diff";
	els.chat.hidden = view !== "chat";
	els.diffView.hidden = view !== "diff";
	els.treeView.hidden = view !== "tree";
	// 输入区与聊天绑定：diff / tree 视图下收起
	els.composer.hidden = view !== "chat";
	els.widgetAbove.hidden = view !== "chat";
	els.widgetBelow.hidden = view !== "chat";
	els.statusbar.hidden = view !== "chat";
	els.queueBar.hidden = view !== "chat" || !els.queueBar.querySelector(".queue-chip");
	els.btnDiffView.classList.toggle("on", view === "diff");
	els.btnTreeView.classList.toggle("on", view === "tree");

	if (view === "diff") refreshDiff();
	if (view === "tree") {
		// 取消待执行的停止（用户可能只是快速切了一下又切回来）
		if (S.watchStopTimer) {
			clearTimeout(S.watchStopTimer);
			S.watchStopTimer = null;
		}
		refreshTree();
		S.watchOn = true;
		if (S.watchRoot !== S.cwd) {
			S.watchRoot = S.cwd;
			// 宿主会等到变更通知真正武装好才返回 true；
			// 返回 false 说明监听没能建立（目录不可访问等）
			window.pi.filesWatch(true, S.cwd)
				.then((ok) => {
					if (!ok) {
						S.watchOn = false;
						S.watchRoot = null;
						console.warn("[tree] 目录监听未建立");
					}
				})
				.catch(() => {
					S.watchOn = false;
					S.watchRoot = null;
				});
		}
	} else if (S.watchOn && !S.watchStopTimer) {
		// 离开文件树：延迟停止监听。
		// 不立即停是为了躲开"视图切换测试/用户在视图间来回点"造成的频繁启停
		// （每次重建 ReadDirectoryChangesW 句柄都有丢事件的窗口）；
		// 但也不能永不停 —— 不看文件树时不该一直占着目录句柄。
		S.watchStopTimer = setTimeout(() => {
			S.watchStopTimer = null;
			if (els.treeView.hidden && S.watchOn) {
				S.watchOn = false;
				S.watchRoot = null;
				window.pi.filesWatch(false).catch(() => {});
			}
		}, 2500);
	}
}

/** 兼容旧调用点（命令面板 / 快捷键仍用 setDiffView）。 */
function setDiffView(on) {
	setView(on ? "diff" : "chat");
}

function fmtDiffStat(plus, minus) {
	const parts = [];
	if (plus) parts.push(`+${plus}`);
	if (minus) parts.push(`−${minus}`);
	return parts.join(" ");
}

/** git status 的 XY → 一个字母 + 语义色类名。 */
function statusBadge(entry) {
	const s = entry.status || "";
	if (s === "??") return { ch: "?", cls: "untracked" };
	if (s.includes("U") || s.includes("A") && s.includes("D")) return { ch: "!", cls: "conflict" };
	if (s[0] === "D" || s[1] === "D") return { ch: "D", cls: "deleted" };
	if (s[0] === "A") return { ch: "A", cls: "added" };
	if (s[0] === "R") return { ch: "R", cls: "renamed" };
	return { ch: "M", cls: "modified" };
}

async function refreshDiff() {
	if (!S.diffView) return;
	S.diffData = null;
	const seq = (S.diffSeq = (S.diffSeq || 0) + 1);
	els.dvFiles.innerHTML = '<div class="dv-empty">正在读取 git 状态…</div>';
	let data;
	try {
		data = await window.pi.gitStatus();
	} catch (err) {
		if (seq !== S.diffSeq) return;
		els.dvFiles.innerHTML = "";
		els.dvPane.innerHTML = `<div class="dv-empty">读取失败：${escapeHtml(err.message)}</div>`;
		return;
	}
	// stale-guard：切项目期间可能有多次请求，旧结果不能覆盖新结果
	if (seq !== S.diffSeq) return;
	S.diffData = data || { isRepo: false };
	renderDiffFiles();
}

function renderDiffFiles() {
	const data = S.diffData || {};
	if (!data.isRepo) {
		els.dvBranch.textContent = "";
		els.dvSummary.textContent = "";
		// 区分"git 没装"与"不是仓库"：两者的处理方式完全不同
		const noGit = data.gitAvailable === false;
		els.dvFiles.innerHTML = `<div class="dv-empty">${noGit ? "找不到 git" : "当前项目不是 git 仓库"}</div>`;
		els.dvPane.innerHTML = noGit
			? `<div class="dv-empty">${escapeHtml(data.error || "请确认 git 已安装且在 PATH 中。")}</div>`
			: '<div class="dv-empty">选择一个 git 仓库内的项目文件夹后可用。</div>';
		return;
	}
	let files = Array.isArray(data.files) ? data.files.slice() : [];
	const totalAll = files.length;

	if (S.diffOnlySession) {
		// 交集：git 有改动 ∩ 本会话碰过。两边路径形态可能不同（绝对 vs 相对），用 pathsMatch 归一
		const root = data.root || "";
		files = files.filter((f) => {
			for (const sp of S.sessionFiles) {
				if (pathsMatch(sp, f.path, root)) return true;
			}
			return false;
		});
	}

	els.dvBranch.textContent = data.branch || "";
	const shown = files.length;
	els.dvSummary.textContent = S.diffOnlySession
		? `${shown} / ${totalAll} 个文件（本会话）`
		: `${shown} 个文件`;

	if (files.length === 0) {
		els.dvFiles.innerHTML = "";
		els.dvPane.innerHTML = S.diffOnlySession
			? '<div class="dv-empty">本会话没有可识别的改动文件。<br><span class="dv-note">只统计被 edit / write 显式指到的文件；bash 命令造成的变化无法识别。</span></div>'
			: '<div class="dv-empty">工作区干净，没有未提交的改动。</div>';
		return;
	}

	// 展开集合与当前可见列表对齐：过滤掉的文件不应继续在右侧显示
	const visible = new Set(files.map((f) => f.path));
	for (const p of [...S.diffOpen]) {
		if (!visible.has(p)) S.diffOpen.delete(p);
	}

	els.dvFiles.innerHTML = "";
	for (const f of files) {
		const badge = statusBadge(f);
		const el = document.createElement("div");
		el.className = "dv-file-item" + (S.diffOpen.has(f.path) ? " open" : "");
		el.dataset.path = f.path;
		el.dataset.staged = f.staged ? "1" : "";
		el.innerHTML =
			`<span class="dv-badge ${badge.cls}">${badge.ch}</span>` +
			`<span class="dv-path">${escapeHtml(f.path)}</span>` +
			`<span class="dv-stat" data-stat="${escapeHtml(f.path)}"></span>` +
			`<button class="dv-discard" title="丢弃该文件的改动" aria-label="丢弃 ${escapeHtml(f.path)} 的改动">` +
				'<svg viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round"><path d="M3 4.5h10M6.5 4.5V3h3v1.5M4.5 4.5l.6 8.5h5.8l.6-8.5"/></svg>' +
			'</button>';
		el.addEventListener("click", (e) => {
			if (e.target.closest(".dv-discard")) {
				e.stopPropagation();
				discardFile(f.path, f.staged, f.origPath);
				return;
			}
			toggleDiffFile(f.path, el);
		});
		els.dvFiles.appendChild(el);
	}

	// 自动展开第一个，避免右侧空着
	if (files.length && !files.some((f) => S.diffOpen.has(f.path))) {
		const first = els.dvFiles.querySelector(".dv-file-item");
		if (first) toggleDiffFile(files[0].path, first);
	} else {
		renderDiffPane();
	}
}

async function toggleDiffFile(path, itemEl) {
	if (S.diffOpen.has(path)) {
		S.diffOpen.delete(path);
		itemEl.classList.remove("open");
		await renderDiffPane();
		return;
	}
	S.diffOpen.add(path);
	itemEl.classList.add("open");
	// 未跟踪文件：git diff 不显示内容（没有基线），改用暂存视图提示
	await renderDiffPane();
}

/** 渲染右侧审查区：把所有已展开文件的 diff 拼起来（含部分暂存双状态与未跟踪文件）。 */
async function renderDiffPane() {
	const paneSeq = (S.diffPaneSeq = (S.diffPaneSeq || 0) + 1);
	const paths = [...S.diffOpen];
	if (paths.length === 0) {
		els.dvPane.innerHTML = '<div class="dv-empty">从左侧选择一个文件查看改动。</div>';
		return;
	}
	els.dvPane.innerHTML = '<div class="dv-empty">正在读取改动…</div>';
	const files = (S.diffData && S.diffData.files) || [];
	// 并发取，任一失败不影响其他
	const results = await Promise.all(paths.map(async (p) => {
		const entry = files.find((f) => f.path === p) || {};
		const sections = [];
		try {
			if (entry.staged && entry.worktree) {
				const [wt, st] = await Promise.all([
					window.pi.gitDiff(p, false),
					window.pi.gitDiff(p, true),
				]);
				sections.push({ label: "工作区改动", staged: false, blocks: (wt && wt.blocks) || [], truncated: !!(wt && wt.truncated) });
				sections.push({ label: "已暂存改动", staged: true, blocks: (st && st.blocks) || [], truncated: !!(st && st.truncated) });
			} else {
				const staged = !!entry.staged;
				const r = await window.pi.gitDiff(p, staged);
				sections.push({ label: "", staged, blocks: (r && r.blocks) || [], truncated: !!(r && r.truncated) });
			}
			return { path: p, entry, sections };
		} catch (err) {
			return { path: p, entry, error: err.message };
		}
	}));
	if (paneSeq !== S.diffPaneSeq || !S.diffData) return;

	els.dvPane.innerHTML = "";
	for (const r of results) {
		const sec = document.createElement("section");
		sec.className = "dv-file";
		const entry = r.entry || {};
		const sections = r.sections || [];
		let totalPlus = 0;
		let totalMinus = 0;
		for (const sItem of sections) {
			for (const b of sItem.blocks) {
				totalPlus += b.plus || 0;
				totalMinus += b.minus || 0;
			}
		}

		let tagHtml = "";
		if (entry.status === "??") tagHtml = '<span class="dv-tag">未跟踪</span>';
		else if (entry.staged && entry.worktree) tagHtml = '<span class="dv-tag">部分暂存</span>';
		else if (entry.staged) tagHtml = '<span class="dv-tag">已暂存</span>';

		const head = document.createElement("div");
		head.className = "dv-file-head";
		head.innerHTML =
			`<span class="dv-file-name">${escapeHtml(r.path)}</span>` +
			`<span class="dv-stat">${fmtDiffStat(totalPlus, totalMinus)}</span>` +
			tagHtml;
		sec.appendChild(head);

		// 统计写回左侧列表
		const statEl = els.dvFiles.querySelector(`[data-stat="${CSS.escape(r.path)}"]`);
		if (statEl) statEl.textContent = fmtDiffStat(totalPlus, totalMinus);

		if (r.error) {
			const e = document.createElement("div");
			e.className = "dv-empty";
			e.textContent = `读取失败：${r.error}`;
			sec.appendChild(e);
		} else {
			const multi = sections.length > 1;
			for (const sItem of sections) {
				if (multi) {
					const sPlus = sItem.blocks.reduce((n, b) => n + (b.plus || 0), 0);
					const sMinus = sItem.blocks.reduce((n, b) => n + (b.minus || 0), 0);
					const sh = document.createElement("div");
					sh.className = "dv-subhead";
					sh.innerHTML = `<span>${escapeHtml(sItem.label)}</span><span>${escapeHtml(fmtDiffStat(sPlus, sMinus) || "无文本差异")}</span>`;
					sec.appendChild(sh);
				}
				if (sItem.blocks.length === 0) {
					const e = document.createElement("div");
					e.className = "dv-empty";
					if (entry.status === "??") {
						e.textContent = "空的新增未跟踪文件（0 字节）。";
					} else {
						e.textContent = sItem.staged ? "索引相对 HEAD 无差异。" : "工作区相对索引无差异（可能只有换行符或权限变化）。";
					}
					sec.appendChild(e);
				} else {
					for (const b of sItem.blocks) sec.appendChild(renderDiffBlock(b));
				}
				// 抓取上限被截断：内容是残缺的，必须明说，不能让用户以为看到了全部
				if (sItem.truncated) {
					const warn = document.createElement("div");
					warn.className = "dv-empty dv-truncated";
					warn.textContent = "这段 diff 超过 8MB，只显示了前面一部分。请在终端查看完整内容。";
					sec.appendChild(warn);
				}
			}
		}
		els.dvPane.appendChild(sec);
	}
}

const MAX_DIFF_LINES = 500;

/** 把一段 unified diff 文本渲染成逐行表格（与聊天内嵌 diff 同一视觉语言）。 */
function renderDiffBlock(block) {
	const wrap = document.createElement("div");
	wrap.className = "dv-block";
	if (block.binary) {
		wrap.innerHTML = '<div class="dv-empty">二进制文件，无法显示文本差异。</div>';
		return wrap;
	}
	const lines = String(block.body || "").split("\n");
	let shown = lines;
	let folded = 0;
	if (lines.length > MAX_DIFF_LINES) {
		const keepHead = Math.floor(MAX_DIFF_LINES * 0.3);
		const keepTail = MAX_DIFF_LINES - keepHead;
		folded = lines.length - keepHead - keepTail;
		shown = lines.slice(0, keepHead);
		wrap.dataset.truncated = "1";
		wrap._tail = lines.slice(lines.length - keepTail);
	}

	const table = document.createElement("div");
	table.className = "diff-table";
	let oldNo = 0;
	let newNo = 0;
	for (const raw of shown) {
		const line = raw.replace(/\r$/, "");
		// 末尾换行产生的空串不渲染（否则会出现无内容的行号行）
		if (line === "") continue;
		// hunk header: @@ -a,b +c,d @@
		const hunk = /^@@ -(\d+)(?:,\d+)? \+(\d+)(?:,\d+)? @@/.exec(line);
		if (hunk) {
			oldNo = Number(hunk[1]);
			newNo = Number(hunk[2]);
			const h = document.createElement("div");
			h.className = "diff-hunk";
			h.textContent = line;
			table.appendChild(h);
			continue;
		}
		if (line.startsWith("diff --git") || line.startsWith("index ") || line.startsWith("--- ") ||
			line.startsWith("+++ ") || line.startsWith("new file") || line.startsWith("deleted file") ||
			line.startsWith("similarity") || line.startsWith("rename ")) {
			continue; // 文件头信息已在 dv-file-head 展示
		}
		let cls = "ctx";
		let sign = "";
		if (line.startsWith("+")) { cls = "plus"; sign = "+"; }
		else if (line.startsWith("-")) { cls = "minus"; sign = "−"; }
		else if (line.startsWith("\\")) { cls = "meta"; }
		const code = line.length ? line.slice(1) : line;

		const row = document.createElement("div");
		row.className = "diff-line " + cls;
		const o = document.createElement("span");
		o.className = "ln";
		o.textContent = cls === "plus" ? "" : (oldNo || "");
		const n = document.createElement("span");
		n.className = "ln";
		n.textContent = cls === "minus" ? "" : (newNo || "");
		const sg = document.createElement("span");
		sg.className = "sign";
		sg.textContent = sign;
		const cd = document.createElement("span");
		cd.className = "code";
		cd.textContent = code;
		row.appendChild(o);
		row.appendChild(n);
		row.appendChild(sg);
		row.appendChild(cd);
		table.appendChild(row);

		if (cls === "ctx") { oldNo++; newNo++; }
		else if (cls === "plus") newNo++;
		else if (cls === "minus") oldNo++;
	}
	wrap.appendChild(table);

	if (folded > 0) {
		const more = document.createElement("button");
		more.className = "dv-more";
		more.textContent = `展开剩余 ${folded} 行`;
		more.addEventListener("click", () => {
			table.innerHTML = "";
			wrap.removeChild(more);
			// 全量重渲染（简单可靠，避免二次状态）
			const full = renderDiffBlock({ ...block, body: (block.body || "") });
			wrap.replaceWith(full);
		});
		wrap.appendChild(more);
	}
	return wrap;
}

/** 丢弃某文件的改动。rename 场景必须带 origPath，否则旧路径的删除会留下。 */
async function discardFile(path, staged, origPath) {
	const what = origPath ? `${origPath} → ${path}` : path;
	const r = await showModal({
		title: "丢弃改动",
		message: `将撤销 ${what} 的全部未提交改动，无法恢复。`,
	});
	if (!r.confirmed) return;
	try {
		await window.pi.gitDiscard(path, staged, origPath);
		toast(`已丢弃 ${what} 的改动`);
		S.diffOpen.delete(path);
		await refreshDiff();
	} catch (err) {
		toast(`丢弃失败：${err.message}`, "error");
	}
}

// ---------------------------------------------------------------------------
// 文件树
// 深度由宿主限制（默认 4 级）；目录懒展开由折叠状态控制，不额外请求。
// ---------------------------------------------------------------------------

/** 统一的 git 状态 → 徽标（与审查页保持一致的语义色）。 */
function treeBadge(git) {
	if (!git || !git.trim()) return null;
	const s = git;
	if (s === "??") return { ch: "?", cls: "untracked" };
	if (s.includes("U")) return { ch: "!", cls: "conflict" };
	if (s.includes("D")) return { ch: "D", cls: "deleted" };
	if (s.includes("A")) return { ch: "A", cls: "added" };
	if (s.includes("R")) return { ch: "R", cls: "renamed" };
	return { ch: "M", cls: "modified" };
}

/**
 * 重扫文件树后重新挂载之前按需展开过的深层目录（relDir 懒加载节点），
 * 防止 FileWatcher 自动刷新把已展开的深层目录退回 truncated 空壳。
 */
async function hydrateOpenTruncatedNodes(nodes, forCwd, seq) {
	for (let pass = 0; pass < 8; pass++) {
		const pending = [];
		const collect = (list) => {
			if (!Array.isArray(list)) return;
			for (const n of list) {
				if (!n || !n.dir) continue;
				const kids = Array.isArray(n.children) ? n.children : [];
				if (n.truncated && kids.length === 0 && S.treeOpen.has(n.path)) {
					pending.push(n);
				} else if (kids.length > 0 && S.treeOpen.has(n.path)) {
					collect(kids);
				}
			}
		};
		collect(nodes);
		if (pending.length === 0) break;
		const subs = await Promise.all(pending.map((n) =>
			window.pi.filesTree(3, forCwd, n.path).catch(() => null),
		));
		if (forCwd !== S.cwd || seq !== S.treeRefreshSeq) return false;
		let hydratedAny = false;
		pending.forEach((n, idx) => {
			const sub = subs[idx];
			if (sub && Array.isArray(sub.nodes)) {
				n.children = sub.nodes;
				n.truncated = false;
				hydratedAny = true;
			} else {
				// 目录已不存在或展开失败：清理展开态，避免出现无子项的"假展开"箭头
				S.treeOpen.delete(n.path);
			}
		});
		if (!hydratedAny) break;
	}
	return true;
}

async function refreshTree() {
	// 合并刷新：watcher 一次保存会触发多轮事件，且用户手动刷新可能叠加。
	// 旧实现每次都清空 DOM 并发新请求，事件风暴下树会一直停在"正在扫描"。
	// 这里用一个在途标记 + 尾部补跑：一次只飞一个请求，期间来的请求合并成一次。
	if (S.treeInFlight) {
		S.treeQueued = true;
		return;
	}
	const forCwd = S.cwd;
	if (!forCwd) return;
	const seq = (S.treeRefreshSeq = (S.treeRefreshSeq || 0) + 1);
	S.treeInFlight = true;
	try {
		let data;
		try {
			data = await window.pi.filesTree(4, forCwd);
		} catch (err) {
			if (forCwd === S.cwd) {
				els.tvNodes.innerHTML = `<div class="tv-empty">读取失败：${escapeHtml(err.message)}</div>`;
			}
			return;
		}
		if (forCwd !== S.cwd || seq !== S.treeRefreshSeq) return;
		const nextData = data || {};
		if (S.treeOpen.size > 0 && Array.isArray(nextData.nodes)) {
			const ok = await hydrateOpenTruncatedNodes(nextData.nodes, forCwd, seq);
			if (!ok || forCwd !== S.cwd) return;
		}
		const prevScroll = els.tvNodes.scrollTop;
		S.treeData = nextData;
		renderTree();
		els.tvNodes.scrollTop = prevScroll;
		if (els.tvPreview && !els.tvPreview.hidden && S.treePreviewPath) {
			previewTreeFile(S.treePreviewPath, { preserveScroll: true });
		}
	} finally {
		S.treeInFlight = false;
		if (S.treeQueued) {
			S.treeQueued = false;
			// 期间有新变化：补跑一次拿最新状态
			refreshTree();
		}
	}
}

function quoteTreePath(relPath) {
	if (!relPath) return;
	const el = els.input;
	el.value = (el.value.replace(/\s*$/, " ") + "@" + relPath + " ").replace(/^\s+/, "");
	setView("chat");
	el.focus();
	el.dispatchEvent(new Event("input", { bubbles: true }));
}

function closeTreePreview() {
	S.treePreviewPath = null;
	S.treePreviewSeq = (S.treePreviewSeq || 0) + 1;
	if (els.tvPreview) {
		els.tvPreview.hidden = true;
		els.tvPreviewPath.textContent = "";
		els.tvPreviewBody.innerHTML = "";
	}
}

async function previewTreeFile(relPath, { preserveScroll = false } = {}) {
	if (!relPath || !S.cwd) return;
	const seq = (S.treePreviewSeq = (S.treePreviewSeq || 0) + 1);
	const forCwd = S.cwd;
	const prevScroll = preserveScroll ? els.tvPreviewBody.scrollTop : 0;
	S.treePreviewPath = relPath;
	els.tvPreview.hidden = false;
	els.tvPreviewPath.textContent = relPath;
	if (!preserveScroll) {
		els.tvPreviewBody.innerHTML = '<div class="tv-empty">正在读取文件内容…</div>';
	}
	try {
		const res = await window.pi.filesRead(relPath, forCwd);
		if (seq !== S.treePreviewSeq || S.cwd !== forCwd) return;
		els.tvPreviewBody.innerHTML = "";
		if (!res || res.binary) {
			els.tvPreviewBody.innerHTML = '<div class="tv-empty">二进制文件，无法在面板内预览。</div>';
			return;
		}
		if (res.truncated) {
			const note = document.createElement("div");
			note.className = "tv-preview-note";
			note.textContent = "文件较大，仅显示前 512 KB。";
			els.tvPreviewBody.appendChild(note);
		}
		const pre = document.createElement("pre");
		const code = document.createElement("code");
		const ext = relPath.split(".").pop().toLowerCase();
		if (ext && /^[a-z0-9]+$/.test(ext)) code.className = `language-${ext}`;
		code.textContent = res.content || "";
		pre.appendChild(code);
		els.tvPreviewBody.appendChild(pre);
		if ((res.content || "").length <= 200000) {
			try { hljs.highlightElement(code); } catch { /* 忽略高亮失败 */ }
		}
		if (preserveScroll) els.tvPreviewBody.scrollTop = prevScroll;
	} catch (err) {
		if (seq !== S.treePreviewSeq || S.cwd !== forCwd) return;
		els.tvPreviewBody.innerHTML = `<div class="tv-empty">读取失败：${escapeHtml(err.message)}</div>`;
	}
}

function renderTree() {
	const data = S.treeData || {};
	const nodes = Array.isArray(data.nodes) ? data.nodes : [];
	els.tvNodes.innerHTML = "";
	if (nodes.length === 0) {
		els.tvNodes.innerHTML = '<div class="tv-empty">该目录下没有可显示的文件。</div>';
		return;
	}
	const frag = document.createDocumentFragment();
	for (const n of nodes) frag.appendChild(treeRow(n, 0));
	els.tvNodes.appendChild(frag);
}

function treeRow(node, depth) {
	const row = document.createElement("div");
	row.className = "tv-row";
	row.style.paddingLeft = 6 + depth * 14 + "px";
	row.setAttribute("role", "treeitem");
	row.dataset.path = node.path;
	const children = Array.isArray(node.children) ? node.children : [];
	const hasKids = node.dir && (children.length > 0 || node.truncated);
	const isExpanded = node.dir && S.treeOpen.has(node.path) && (children.length > 0 || !!node._loading);
	if (node.dir) row.setAttribute("aria-expanded", isExpanded ? "true" : "false");

	// 折叠箭头（仅目录有）
	const chev = document.createElement("span");
	chev.className = "tv-chev";
	if (hasKids) {
		chev.innerHTML = '<svg viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M6 3.5L10.5 8 6 12.5"/></svg>';
	}
	row.appendChild(chev);

	const icon = document.createElement("span");
	icon.className = "tv-icon";
	icon.innerHTML = node.dir
		? '<svg viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linejoin="round"><path d="M1.8 4.6h4.1l1.5 1.9h6.8v6.2H1.8z"/></svg>'
		: '<svg viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linejoin="round"><path d="M4 2.4h5l3 3v9.2H4z"/><path d="M9 2.4v3h3"/></svg>';
	row.appendChild(icon);

	const name = document.createElement("span");
	name.className = "tv-name" + (node.dir ? " dir" : "");
	name.textContent = node.name;
	name.title = node.path;
	row.appendChild(name);

	const badge = treeBadge(node.git);
	if (badge) {
		const b = document.createElement("span");
		b.className = "dv-badge " + badge.cls + " tv-badge";
		b.textContent = badge.ch;
		row.appendChild(b);
	}

	if (node.truncated) {
		const t = document.createElement("span");
		t.className = "tv-trunc";
		t.textContent = node._loading ? "加载中…" : "…";
		t.title = "点击按需展开该子目录";
		row.appendChild(t);
	}

	if (hasKids) {
		row.addEventListener("click", async () => {
			if (isExpanded) {
				S.treeOpen.delete(node.path);
				renderTree();
				return;
			}
			if (node.truncated && children.length === 0) {
				if (node._loading) return;
				const forCwd = S.cwd;
				node._loading = true;
				S.treeOpen.add(node.path);
				renderTree();
				try {
					const sub = await window.pi.filesTree(3, forCwd, node.path);
					if (forCwd !== S.cwd) return;
					node.children = (sub && Array.isArray(sub.nodes)) ? sub.nodes : [];
					node.truncated = false;
				} catch (err) {
					S.treeOpen.delete(node.path);
					toast(`展开目录失败：${err.message}`, "error");
				} finally {
					node._loading = false;
				}
				renderTree();
				return;
			}
			S.treeOpen.add(node.path);
			renderTree();
		});
	} else if (!node.dir) {
		// 单击文件：插到输入框（与命令面板的文件行为一致）
		row.addEventListener("click", () => quoteTreePath(node.path));
		row.classList.add("file");
	}

	row.addEventListener("contextmenu", (e) => {
		e.preventDefault();
		e.stopPropagation();
		const items = [];
		if (!node.dir) {
			items.push({ label: "预览文件内容", action: () => previewTreeFile(node.path) });
		}
		items.push({ label: "引用到输入框 (@)", action: () => quoteTreePath(node.path) });
		items.push({ sep: true });
		items.push({
			label: "打开所在文件夹",
			action: () => window.pi.openFileDir(node.path, S.cwd).then((err) => err && toast(`打开失败：${err}`, "error")),
		});
		items.push({ label: "复制相对路径", action: () => copyToClipboard(node.path, "已复制相对路径") });
		items.push({
			label: "复制完整路径",
			action: () => {
				const root = (S.treeData && S.treeData.root) || S.cwd || "";
				const sep = root.includes("\\") ? "\\" : "/";
				const full = root ? root.replace(/[\\/]+$/, "") + sep + node.path.replace(/\//g, sep) : node.path;
				copyToClipboard(full, "已复制完整路径");
			},
		});
		openCtxMenu(e.clientX, e.clientY, items);
	});

	const wrap = document.createElement("div");
	wrap.appendChild(row);
	if (node.dir && S.treeOpen.has(node.path) && children.length) {
		const kids = document.createElement("div");
		kids.setAttribute("role", "group");
		for (const c of children) kids.appendChild(treeRow(c, depth + 1));
		wrap.appendChild(kids);
	} else if (node.dir && S.treeOpen.has(node.path) && node.truncated && node._loading) {
		const hint = document.createElement("div");
		hint.className = "tv-empty";
		hint.style.paddingLeft = 6 + (depth + 1) * 14 + "px";
		hint.textContent = "正在加载子目录…";
		wrap.appendChild(hint);
	}
	return wrap;
}


// 四个来源统一成一个扁平列表，按分组排序；Tab 循环切换分组过滤。
// 内置操作用固定 id（pal-act-*），便于验收脚本稳定定位。
// ---------------------------------------------------------------------------

// 分组顺序即优先级：用户打开面板最常见的意图排前面。
// 有查询时排序由分数决定，这个顺序只影响同分与空查询时的排布。
const PAL_GROUPS = ["会话", "命令", "操作", "项目", "文件"];

/** 内置操作：面板里能直接做的事，不依赖 pi。 */
function paletteActions() {
	const acts = [
		{ id: "new-chat", label: "新建对话", hint: "Ctrl+N", run: () => newChat() },
		{ id: "fork-session", label: "从历史消息分叉", run: () => openForkPicker() },
		{ id: "compact-session", label: "压缩上下文", run: () => openCompactPrompt() },
		{ id: "toggle-diff", label: S.diffView ? "返回聊天" : "审查", hint: "Ctrl+D", run: () => setDiffView(!S.diffView) },
		{ id: "toggle-tree", label: els.treeView.hidden ? "文件树" : "返回聊天", hint: "Ctrl+E", run: () => setView(els.treeView.hidden ? "tree" : "chat") },
		{ id: "model", label: "切换模型 / 思考强度", hint: "Ctrl+T", run: () => { if (!els.modelPill.disabled) { openModelMenu(); els.mmSearch.focus(); } } },
		{ id: "settings", label: "打开设置", run: () => els.btnSettings.click() },
		{ id: "export", label: "导出会话（HTML）", run: () => els.tmExport.click() },
		{ id: "open-session-dir", label: "打开会话文件夹", run: () => openSessionDir() },
		{ id: "open-config", label: "打开 pi 配置", run: () => els.btnOpenConfig.click() },
		{ id: "open-log", label: "打开日志", run: () => els.btnOpenLog.click() },
		{ id: "copy-diag", label: "复制诊断信息", run: () => els.btnCopyDiagnostics.click() },
	];
	if (!document.getElementById("app").classList.contains("side-hidden")) {
		acts.push({ id: "hide-sidebar", label: "隐藏侧栏", run: () => { applySidebarHidden(true); localStorage.setItem("side-hidden", "1"); } });
	} else {
		acts.push({ id: "show-sidebar", label: "显示侧栏", run: () => { applySidebarHidden(false); localStorage.setItem("side-hidden", ""); } });
	}
	return acts;
}

/** 会话项：当前项目的历史会话（复用 refreshSessions 已经拿到的列表）。 */
async function paletteSessions() {
	if (!S.cwd) return [];
	try {
		const list = await window.pi.listSessions(S.cwd);
		return list
			.filter((s) => normPath(s.cwd) === normPath(S.cwd))
			.sort((a, b) => b.mtime - a.mtime)
			.slice(0, 50)
			.map((s) => ({
				id: "sess:" + s.file,
				label: s.name || s.snippet || "(未命名)",
				hint: relTime(s.mtime),
				run: () => activateSession(s.cwd, s.file),
			}));
	} catch {
		return [];
	}
}

/** 文件项：仅当输入以 @ 开头或已有非空查询时才提示，避免把几千个文件塞进首屏。 */
function paletteFiles(query) {
	if (!S.files || !query) return [];
	const q = query.replace(/^@/, "").toLowerCase();
	if (!q) return [];
	return S.files
		.filter((f) => f.toLowerCase().includes(q))
		.slice(0, 30)
		.map((f) => ({
			id: "file:" + f,
			label: f,
			hint: "引用到输入框",
			run: () => {
				const el = els.input;
				el.value = (el.value.replace(/\s*$/, " ") + "@" + f + " ").replace(/^\s+/, "");
				setView("chat");
				el.focus();
				el.dispatchEvent(new Event("input", { bubbles: true }));
			},
		}));
}

async function buildPaletteIndex() {
	const out = { 会话: [], 命令: [], 操作: [], 项目: [], 文件: [] };
	for (const a of paletteActions()) out["操作"].push(a);

	for (const c of S.commandsCache || []) {
		out["命令"].push({
			id: "cmd:" + c.name,
			label: "/" + c.name,
			hint: c.description || c.source || "",
			run: () => {
				els.input.value = "/" + c.name + " ";
				els.input.focus();
				els.input.dispatchEvent(new Event("input", { bubbles: true }));
			},
		});
	}

	out["会话"] = await paletteSessions();

	// 项目：最近打开过的目录
	try {
		const recents = await window.pi.getRecents();
		for (const r of recents || []) {
			out["项目"].push({
				id: "proj:" + r.path,
				label: basename(r.path),
				hint: tildify(r.path),
				run: () => startProject(r.path),
			});
		}
	} catch { /* 忽略 */ }

	return out;
}

/** 模糊匹配：子序列匹配（字符按序出现即可），并给出一个粗糙的排序分。 */
function palScore(text, query) {
	if (!query) return 1;
	const t = String(text).toLowerCase();
	const q = query.toLowerCase();
	// 连续子串命中优先
	const idx = t.indexOf(q);
	if (idx === 0) return 1000;
	if (idx > 0) return 800 - idx;
	// 退化为子序列匹配
	let ti = 0;
	let hits = 0;
	for (const ch of q) {
		const found = t.indexOf(ch, ti);
		if (found < 0) return 0;
		ti = found + 1;
		hits++;
	}
	return 100 + hits;
}

let palState = { index: null, items: [], highlight: 0, groupFilter: null, query: "" };

async function openPalette() {
	els.paletteOverlay.hidden = false;
	els.palSearch.value = "";
	palState.query = "";
	palState.groupFilter = null;
	palState.highlight = 0;
	els.palList.innerHTML = '<div class="pal-empty">正在收集…</div>';
	els.palSearch.focus();

	palState.index = await buildPaletteIndex();
	// 文件是惰性加载的（@ 提及共用缓存）
	if (!filesCacheValid()) {
		loadProjectFiles(() => {
			if (!els.paletteOverlay.hidden) renderPalette();
		});
	}
	renderPalette();
}

function closePalette() {
	els.paletteOverlay.hidden = true;
	palState.index = null;
	els.palSearch.blur();
}

function palVisibleItems() {
	if (!palState.index) return [];
	const q = palState.query.trim();
	// 文件分组的查询要剥掉 @ 前缀：@ 是"我要找文件"的信号，不是文件名的一部分
	const fileQ = q.replace(/^@/, "");
	const scored = [];
	for (const g of PAL_GROUPS) {
		if (palState.groupFilter && palState.groupFilter !== g) continue;
		const gq = g === "文件" ? fileQ : q;
		let list = palState.index[g] || [];
		if (g === "文件") list = list.concat(paletteFiles(q));
		for (const it of list) {
			// label 命中优先；label 完全不命中时才看 hint（且只算"包含"，
			// 不走子序列，否则 description 里随便一个 d 都会把 skill 全捞进来）
			let s = palScore(it.label, gq);
			if (s === 0 && gq && it.hint && String(it.hint).toLowerCase().includes(gq.toLowerCase())) {
				s = 50;
			}
			// 分组名也参与匹配：搜"会话"应当能列出会话项本身，
			// 否则用户会以为这一类是空的（分组名不是项内容，排得靠后）
			if (s === 0 && gq && g.toLowerCase().includes(gq.toLowerCase())) {
				s = 10;
			}
			// 文件是噪音源：路径很长，关键词很容易在某个深层目录名里命中
			// （"操作" 命中 "操作系统.pdf"），把真正的命令/操作挤下去。
			// 按档次压到 hint 级以下，除非用户显式用 @ 找文件。
			if (s > 0 && g === "文件" && !/^@/.test(q)) s = Math.min(s * 0.1, 20);
			if (s > 0) scored.push({ ...it, _group: g, _score: s });
		}
	}
	// 有查询时按分数排序；无查询时保持分组顺序
	if (q) scored.sort((a, b) => b._score - a._score);
	else scored.sort((a, b) => PAL_GROUPS.indexOf(a._group) - PAL_GROUPS.indexOf(b._group));
	return scored.slice(0, 60);
}

function renderPalette() {
	const items = palVisibleItems();
	palState.items = items;
	if (palState.highlight >= items.length) palState.highlight = Math.max(0, items.length - 1);

	els.palScope.textContent = palState.groupFilter || "全部";
	els.palList.innerHTML = "";
	if (items.length === 0) {
		els.palList.innerHTML = '<div class="pal-empty">没有匹配项</div>';
		return;
	}

	let lastGroup = null;
	items.forEach((it, i) => {
		if (it._group !== lastGroup) {
			lastGroup = it._group;
			const h = document.createElement("div");
			h.className = "pal-group";
			h.textContent = it._group;
			els.palList.appendChild(h);
		}
		const el = document.createElement("div");
		el.className = "pal-item" + (i === palState.highlight ? " hl" : "");
		el.setAttribute("role", "option");
		el.setAttribute("aria-selected", i === palState.highlight ? "true" : "false");
		el.dataset.palId = it.id;
		const label = document.createElement("span");
		label.className = "pal-label";
		label.textContent = it.label;
		const hint = document.createElement("span");
		hint.className = "pal-hint";
		hint.textContent = it.hint || "";
		el.appendChild(label);
		el.appendChild(hint);
		el.addEventListener("click", () => runPaletteItem(i));
		els.palList.appendChild(el);
	});
	scrollPaletteIntoView();
}

function scrollPaletteIntoView() {
	const hl = els.palList.querySelector(".pal-item.hl");
	if (hl) hl.scrollIntoView({ block: "nearest" });
}

async function runPaletteItem(i) {
	const it = palState.items[i];
	if (!it) return;
	closePalette();
	try {
		await it.run();
	} catch (err) {
		toast(`执行失败：${err.message}`, "error");
	}
}

els.paletteOverlay.addEventListener("click", (e) => {
	if (e.target === els.paletteOverlay) closePalette();
});

els.palSearch.addEventListener("input", () => {
	palState.query = els.palSearch.value;
	palState.highlight = 0;
	renderPalette();
});

els.palSearch.addEventListener("keydown", (e) => {
	if (e.key === "Escape") { e.preventDefault(); closePalette(); return; }
	if (e.key === "ArrowDown") {
		e.preventDefault();
		if (!palState.items.length) return;
		palState.highlight = (palState.highlight + 1) % palState.items.length;
		renderPalette();
		return;
	}
	if (e.key === "ArrowUp") {
		e.preventDefault();
		if (!palState.items.length) return;
		palState.highlight = (palState.highlight - 1 + palState.items.length) % palState.items.length;
		renderPalette();
		return;
	}
	if (e.key === "Tab") {
		e.preventDefault();
		// 循环切换分组过滤：全部 → 操作 → 命令 → 会话 → 文件 → 项目 → 全部
		const order = [null, ...PAL_GROUPS];
		const cur = order.indexOf(palState.groupFilter);
		palState.groupFilter = order[(cur + 1) % order.length];
		palState.highlight = 0;
		renderPalette();
		return;
	}
	if (e.key === "Enter") {
		e.preventDefault();
		runPaletteItem(palState.highlight);
	}
});


function bubbleUserText(el) {
	// 跳过右上/左侧操作按钮文案（图标无文本，防御起见仅取文本节点或内容块）
	const parts = [];
	for (const node of el.childNodes) {
		if (node.nodeType === Node.TEXT_NODE) parts.push(node.textContent || "");
		else if (node.nodeType === Node.ELEMENT_NODE && !node.classList.contains("msg-fork-btn") && node.tagName !== "IMG") {
			parts.push(node.textContent || "");
		}
	}
	return parts.join("").replace(/\s+/g, " ").trim();
}

function attachForkButton(el, entryId) {
	let btn = el.querySelector(".msg-fork-btn");
	if (!entryId) {
		if (btn) btn.remove();
		return;
	}
	if (!btn) {
		btn = document.createElement("button");
		btn.type = "button";
		btn.className = "msg-fork-btn";
		btn.title = "从此处分叉会话";
		btn.setAttribute("aria-label", "从此处分叉会话");
		btn.innerHTML = ICON_FORK;
		el.appendChild(btn);
	}
	btn.onclick = (e) => {
		e.stopPropagation();
		forkByEntryId(entryId);
	};
}

/** 根据 get_fork_messages 返回的可分叉点给对应的用户气泡挂分叉按钮。 */
function decorateForkButtons() {
	const forks = Array.isArray(S.forkMessages) ? S.forkMessages : [];
	const bubbles = [...els.chat.querySelectorAll(".msg-user")];
	let fi = 0;
	for (const el of bubbles) {
		const bText = bubbleUserText(el);
		let matchedId = null;
		for (let k = fi; k < forks.length; k++) {
			const fText = String(forks[k].text || "").replace(/\s+/g, " ").trim();
			if (fText === bText || (!bText && !fText)) {
				matchedId = forks[k].entryId;
				fi = k + 1;
				break;
			}
		}
		attachForkButton(el, matchedId);
	}
}

async function refreshForkMessages() {
	if (!S.cwd || S.connect.status !== "ready") return;
	try {
		const r = await command({ type: "get_fork_messages", timeoutMs: 8000 });
		S.forkMessages = (r && r.data && Array.isArray(r.data.messages)) ? r.data.messages : [];
		decorateForkButtons();
	} catch {
		/* 忽略旧版本或不适用状态的探测失败 */
	}
}

async function forkByEntryId(entryId) {
	if (!entryId || !S.cwd) return;
	if (S.streaming || S.bashRunning) {
		toast("请等待当前生成或命令结束后再分叉", "warning");
		return;
	}
	try {
		const r = await command({ type: "fork", entryId, timeoutMs: 10000 });
		if (r.data && r.data.cancelled) {
			toast("分叉操作被扩展取消", "warning");
			return;
		}
		clearChat();
		S.firstUserText = null;
		S.explicitName = "";
		await rebuildFromState();
		appendNotice("已从选定消息分叉出新分支");
		if (r.data && typeof r.data.text === "string" && r.data.text) {
			els.input.value = r.data.text;
			autosizeInput();
		}
		els.input.focus();
	} catch (err) {
		toast(`分叉失败：${err.message}`, "error");
	}
}

async function openForkPicker() {
	if (!S.cwd || S.connect.status !== "ready") {
		toast("请先打开项目文件夹", "warning");
		return;
	}
	if (S.streaming || S.bashRunning) {
		toast("请等待当前生成或命令结束后再分叉", "warning");
		return;
	}
	let list = [];
	try {
		const r = await command({ type: "get_fork_messages", timeoutMs: 10000 });
		list = (r && r.data && Array.isArray(r.data.messages)) ? r.data.messages : [];
		S.forkMessages = list;
		decorateForkButtons();
	} catch (err) {
		toast(`获取可分叉消息失败：${err.message}`, "error");
		return;
	}
	if (list.length === 0) {
		toast("当前会话暂无可分叉的历史消息", "info");
		return;
	}
	const reversed = list.slice().reverse();
	const options = reversed.map((m, idx) => {
		const num = list.length - idx;
		const preview = String(m.text || "").replace(/\s+/g, " ").trim().slice(0, 72) || "(空消息)";
		return { label: `#${num} · ${preview}`, value: m.entryId };
	});
	const picked = await showModal({
		title: "从历史消息分叉",
		message: "选择一条用户消息作为分叉起点（原消息内容会填入输入框供微调）：",
		options,
		optionsAlignLeft: true,
	});
	if (!picked.cancelled && picked.value) {
		await forkByEntryId(picked.value);
	}
}

function appendUserBubble(msg) {
	const el = document.createElement("div");
	el.className = "msg-user";
	if (S.firstUserText === null) {
		const text = typeof msg.content === "string" ? msg.content : blocksToText(msg.content);
		if (text && text.trim()) {
			S.firstUserText = text;
			updateTitleDisplay();
		}
	}
	const content = msg.content;
	if (typeof content === "string") {
		el.textContent = content;
	} else if (Array.isArray(content)) {
		for (const b of content) {
			if (b.type === "text") {
				const t = document.createElement("div");
				t.textContent = b.text;
				el.appendChild(t);
			} else if (b.type === "image") {
				const img = document.createElement("img");
				img.src = `data:${b.mimeType};base64,${b.data}`;
				el.appendChild(img);
			}
		}
	}
	els.chat.appendChild(el);
	scrollBottom();
}

/**
 * 把 markdown 文本渲染进元素。
 * highlight=false 用于流式中间帧：innerHTML 每帧全量重建会让 hljs 对所有代码块重复高亮，
 * 长回复+大代码块时每帧成本线性上涨导致卡顿；流式期间不高亮，text_end 定稿时一次高亮。
 */
let lazyHljsObserver = null;
function ensureLazyHljsObserver() {
	if (lazyHljsObserver || typeof IntersectionObserver !== "function") return lazyHljsObserver;
	lazyHljsObserver = new IntersectionObserver((entries, obs) => {
		for (const entry of entries) {
			if (!entry.isIntersecting) continue;
			const block = entry.target;
			obs.unobserve(block);
			if (block.dataset.hljsDone) continue;
			block.dataset.hljsDone = "1";
			try { hljs.highlightElement(block); } catch { /* 忽略高亮失败 */ }
		}
	}, { root: els.chat, rootMargin: "320px 0px" });
	return lazyHljsObserver;
}

/** Markdown 渲染（支持 boolean highlight 或 { highlight, lazyHighlight }）。 */
function renderMarkdownInto(el, text, opts = true) {
	const highlight = typeof opts === "object" ? opts.highlight !== false : opts !== false;
	const lazyHighlight = typeof opts === "object" ? !!opts.lazyHighlight : false;
	el.innerHTML = md(text);
	if (!highlight) return;
	const obs = lazyHighlight ? ensureLazyHljsObserver() : null;
	el.querySelectorAll("pre code").forEach((block) => {
		if (obs) {
			obs.observe(block);
		} else {
			block.dataset.hljsDone = "1";
			try { hljs.highlightElement(block); } catch { /* 忽略高亮失败 */ }
		}
	});
	el.querySelectorAll("pre").forEach((pre) => {
		if (!pre.parentNode || pre.parentNode.classList.contains("code-block")) return;
		const wrap = document.createElement("div");
		wrap.className = "code-block";
		pre.parentNode.insertBefore(wrap, pre);
		wrap.appendChild(pre);
		wrap.appendChild(makeCopyButton(() => (pre.querySelector("code") || pre).textContent || "", {
			cls: "code-copy",
			title: "复制代码",
		}));
	});
}

function makeUsageLine(usage) {
	if (!usage || !usage.totalTokens) return null;
	const line = document.createElement("div");
	line.className = "usage-line";
	const tok = document.createElement("span");
	tok.textContent = `${fmtTokens(usage.totalTokens)} tok`;
	line.appendChild(tok);
	// 费用：pi 的 Usage.cost.total 是真实字段；为 0 或缺失时不显示第二段
	const cost = usage.cost && typeof usage.cost.total === "number" ? usage.cost.total : null;
	if (cost != null && cost > 0) {
		const sep = document.createElement("span");
		sep.className = "sep";
		sep.textContent = "·";
		const c = document.createElement("span");
		c.textContent = `$${cost < 0.01 ? cost.toFixed(4) : cost.toFixed(3)}`;
		line.appendChild(sep);
		line.appendChild(c);
	}
	return line;
}

/** 静态渲染一条助手消息（历史重建、message_end 定稿共用）。 */
function renderAssistantFinal(msg, { liveRoot = null, lazyHighlight = false } = {}) {
	const root = liveRoot || document.createElement("div");
	root.className = "msg-assistant";
	root.innerHTML = "";
	const cards = new Map();

	for (const block of msg.content || []) {
		if (block.type === "thinking") {
			const d = document.createElement("details");
			d.className = "thinking";
			const summary = document.createElement("summary");
			summary.innerHTML = ICON_CHEV + ICON_THINK + "<span>思考</span>";
			const pre = document.createElement("pre");
			pre.textContent = block.thinking || (block.redacted ? "[已隐去]" : "");
			d.appendChild(summary);
			d.appendChild(pre);
			root.appendChild(d);
		} else if (block.type === "text") {
			const t = document.createElement("div");
			t.className = "assistant-text";
			renderMarkdownInto(t, block.text, { highlight: true, lazyHighlight });
			root.appendChild(t);
		} else if (block.type === "toolCall") {
			noteTouchedFile(block.name, block.arguments);
			const card = createToolCard(block.name, argsSummary(block.name, block.arguments), block.arguments);
			ensureRail(root).appendChild(card.el);
			cards.set(block.id, card);
			S.toolCards.set(block.id, card);
		}
	}

	const replyText = (msg.content || [])
		.filter((b) => b.type === "text" && b.text)
		.map((b) => b.text)
		.join("\n\n")
		.trim();
	const usage = makeUsageLine(msg.usage);
	if (usage || replyText) {
		const foot = document.createElement("div");
		foot.className = "msg-foot";
		if (usage) foot.appendChild(usage);
		if (replyText) {
			foot.appendChild(makeCopyButton(() => replyText, {
				cls: "msg-copy",
				title: "复制整条回复",
				textLabel: "复制",
			}));
		}
		root.appendChild(foot);
	}

	if (msg.stopReason === "error" && msg.errorMessage) {
		root.appendChild(makeNotice(msg.errorMessage, "error"));
	} else if (msg.stopReason === "aborted") {
		root.appendChild(makeNotice("已中止", "warn"));
	}

	if (!liveRoot) els.chat.appendChild(root);
	return { root, cards };
}

/** 从工具参数提取 edit/write 的旧/新文本（ 兼容多种字段名）。 */
const EDIT_OLD_KEYS = ["oldText", "old_string", "oldStr", "old_str", "oldContent", "old_content", "old", "before", "search"];
const EDIT_NEW_KEYS = ["newText", "new_string", "newStr", "new_str", "newContent", "new_content", "new", "after", "replace"];
function extractEditDiff(args) {
	if (!args || typeof args !== "object") return null;
	const pick = (obj, keys) => {
		for (const k of keys) {
			if (typeof obj[k] === "string" && obj[k].length) return obj[k];
		}
		return null;
	};
	const diffs = [];
	// pi 的 edit 工具： { path, edits: [{oldText,newText}, ...] }
	if (Array.isArray(args.edits)) {
		for (const e of args.edits) {
			if (!e || typeof e !== "object") continue;
			const o = pick(e, EDIT_OLD_KEYS);
			const n = pick(e, EDIT_NEW_KEYS);
			if (o != null || n != null) diffs.push({ oldText: o ?? "", newText: n ?? "" });
		}
	}
	// 兼容平铺字段
	const oldText = pick(args, EDIT_OLD_KEYS);
	const newText = pick(args, EDIT_NEW_KEYS);
	if (oldText != null || newText != null) diffs.push({ oldText: oldText ?? "", newText: newText ?? "" });
	if (diffs.length === 0) {
		// write 工具： content/patch 全为新增
		const content = typeof args.content === "string" ? args.content : typeof args.patch === "string" ? args.patch : null;
		if (content != null) diffs.push({ oldText: "", newText: content });
	}
	return diffs.length ? diffs : null;
}

/** 在工具卡片里渲染红绿行 diff（ 插入到详情开头）。
 *  类名契约：.edit-diff 内必须有 .minus / .plus，其 textContent 包含变更内容（p1a 验收依赖）。
 *  pi 的 edit 只给 oldText / newText，不提供行号 —— 所以不画行号槽。 */
function renderDiffInto(cardEl, diffs) {
	if (!Array.isArray(diffs) || diffs.length === 0) return;
	const wrap = document.createElement("div");
	wrap.className = "edit-diff";
	const maxLines = 160;
	const maxDiffs = 6;
	const addBlock = (text, cls, prefix) => {
		if (!text) return;
		const lines = text.split("\n");
		const el = document.createElement("div");
		el.className = "diff-block " + cls;
		// 逐行渲染：符号列与代码列分离，但 textContent 仍是「− 代码」
		for (const line of lines.slice(0, maxLines)) {
			const row = document.createElement("div");
			row.className = "diff-row";
			const sign = document.createElement("span");
			sign.className = "sign";
			sign.textContent = prefix;
			const code = document.createElement("span");
			code.className = "code";
			code.textContent = line;
			row.appendChild(sign);
			row.appendChild(code);
			el.appendChild(row);
		}
		if (lines.length > maxLines) {
			const more = document.createElement("div");
			more.className = "diff-ellipsis";
			more.textContent = `…（ ${lines.length - maxLines} 行省略）`;
			el.appendChild(more);
		}
		wrap.appendChild(el);
	};
	for (const d of diffs.slice(0, maxDiffs)) {
		addBlock(d.oldText, "minus", "−");
		addBlock(d.newText, "plus", "+");
	}
	const body = cardEl.querySelector(".tool-body");
	if (body) body.insertBefore(wrap, body.firstChild);
}

// 写类工具：完成时用实心墨点区别于只读工具（"改动了东西" vs "只是读了"）
const WRITE_TOOLS = new Set(["edit", "write", "bash", "powershell", "str_replace_editor"]);

/**
 * 工具轨：同一回合里连续的多个工具调用挂到同一条竖线上，读起来像事务日志。
 * 已存在且是最后一个子节点时复用，避免中间插入了文本块后还往里塞。
 */
function ensureRail(parent) {
	const last = parent.lastElementChild;
	if (last && last.classList && last.classList.contains("rail")) return last;
	const rail = document.createElement("div");
	rail.className = "rail";
	parent.appendChild(rail);
	return rail;
}

/** 工具卡片的图标（内联 SVG，不用 emoji）。 */
const ICON_TOOL_CARET = '<svg class="rail-caret" viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M6 3.5L10.5 8 6 12.5"/></svg>';
const ICON_TOOL_OK = '<svg viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><path d="M3.2 8.6l3.2 3.2 6.4-7.2"/></svg>';
const ICON_TOOL_ERR = '<svg viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round"><path d="M4.2 4.2l7.6 7.6M11.8 4.2l-7.6 7.6"/></svg>';

/**
 * 工具卡片 = 轨道上的一项。
 * 结构：.tool-card > .rail-dot + details > (summary.tool-head + .tool-body)
 * 外层用 <details> 承载展开，summary 自带键盘可达性（Enter/Space），
 * 不再需要手写 click 处理与 aria-expanded 维护。
 */
function createToolCard(toolName, summary, args) {
	const isWrite = WRITE_TOOLS.has(toolName);

	const el = document.createElement("details");
	el.className = "tool-card running";
	el.dataset.state = "run";
	if (isWrite) el.dataset.write = "1";

	const dot = document.createElement("span");
	dot.className = "rail-dot";
	el.appendChild(dot);

	const head = document.createElement("summary");
	head.className = "tool-head";
	const name = document.createElement("span");
	name.className = "tool-name";
	name.textContent = toolName;
	const sum = document.createElement("span");
	sum.className = "tool-args-summary";
	sum.textContent = summary || "";
	const delta = document.createElement("span");
	delta.className = "rail-delta";
	const state = document.createElement("span");
	state.className = "tool-state";
	state.innerHTML = '<span class="spinner"></span>';
	head.appendChild(name);
	head.appendChild(sum);
	head.appendChild(delta);
	head.appendChild(state);
	head.insertAdjacentHTML("beforeend", ICON_TOOL_CARET);
	el.appendChild(head);

	const body = document.createElement("div");
	body.className = "tool-body";
	const argsPre = document.createElement("pre");
	argsPre.className = "tool-args-pre";
	const argsLabel = document.createElement("div");
	argsLabel.className = "label";
	argsLabel.textContent = "参数";
	const outLabel = document.createElement("div");
	outLabel.className = "label";
	outLabel.textContent = "输出";
	outLabel.hidden = true;
	const outPre = document.createElement("pre");
	outPre.className = "tool-out-pre";
	body.appendChild(argsLabel);
	body.appendChild(argsPre);
	body.appendChild(outLabel);
	body.appendChild(outPre);
	el.appendChild(body);

	const card = {
		el,
		nameEl: name,
		sumEl: sum,
		stateEl: state,
		deltaEl: delta,
		argsPre,
		outPre,
		outLabel,
		setArgs(argsObj) {
			argsPre.textContent = argsObj ? JSON.stringify(argsObj, null, 2) : "(无)";
			if (!card._diffRendered && (toolName === "edit" || toolName === "write")) {
				const d = extractEditDiff(argsObj);
				if (d) {
					renderDiffInto(el, d);
					renderDeltaInto(delta, d);
					card._diffRendered = true;
				}
			}
		},
		setSummary(text) {
			sum.textContent = text || "";
		},
		setOutput(text) {
			outPre.textContent = text;
			outLabel.hidden = !text;
		},
		finish({ isError, durationMs }) {
			el.classList.remove("running");
			el.classList.add(isError ? "error" : "ok");
			el.dataset.state = isError ? "err" : "ok";
			const secs = durationMs != null ? (durationMs / 1000).toFixed(1) + "s" : "";
			state.innerHTML = isError
				? ICON_TOOL_ERR + (secs ? ` ${secs}` : "")
				: ICON_TOOL_OK + (secs ? ` ${secs}` : "");
		},
	};
	if (args) card.setArgs(args);
	return card;
}

/** 写操作的行数差：+N −M（由 diff 文本真实计算，不猜）。 */
function renderDeltaInto(deltaEl, diffs) {
	let plus = 0;
	let minus = 0;
	for (const d of diffs) {
		if (d.newText) plus += d.newText.split("\n").length;
		if (d.oldText) minus += d.oldText.split("\n").length;
	}
	if (!plus && !minus) return;
	deltaEl.innerHTML =
		(plus ? `<span class="plus">+${plus}</span>` : "") +
		(minus ? `<span class="minus">−${minus}</span>` : "");
}

function appendToolResultStandalone(msg) {
	const card = createToolCard(msg.toolName, argsSummary(msg.toolName, null), null);
	fillCardFromResult(card, msg);
	ensureRail(els.chat).appendChild(card.el);
	scrollBottom();
}

function fillCardFromResult(card, msg) {
	card.setOutput(blocksToText(msg.content));
	card.finish({ isError: !!msg.isError, durationMs: null });
}

function makeBashBlock(commandText, { live = false } = {}) {
	const el = document.createElement("div");
	el.className = "msg-bash";
	const head = document.createElement("div");
	head.className = "msg-bash-head";
	const cmd = document.createElement("div");
	cmd.className = "cmd";
	cmd.textContent = "$ " + commandText;
	head.appendChild(cmd);
	let stopBtn = null;
	if (live) {
		stopBtn = document.createElement("button");
		stopBtn.type = "button";
		stopBtn.className = "btn bash-abort";
		stopBtn.textContent = "中止";
		stopBtn.onclick = () => abortActiveBash();
		head.appendChild(stopBtn);
	}
	const out = document.createElement("div");
	out.className = "out";
	el.appendChild(head);
	el.appendChild(out);
	return { el, outEl: out, stopBtn };
}

function appendBashExecution(msg) {
	const { el, outEl } = makeBashBlock(msg.command || "");
	outEl.textContent = msg.output || (msg.exitCode != null ? `(退出码 ${msg.exitCode})` : "");
	if (msg.truncated) {
		const note = document.createElement("div");
		note.className = "out";
		note.textContent = "… 输出已截断";
		el.appendChild(note);
	}
	els.chat.appendChild(el);
	scrollBottom();
}

async function abortActiveBash() {
	if (!S.bashRunning) return;
	try {
		await command({ type: "abort_bash", timeoutMs: 5000 });
	} catch (err) {
		toast(`中止命令失败：${err.message}`, "error");
	}
}

async function runBashCommand(cmdText) {
	if (!S.cwd || S.connect.status !== "ready") {
		toast("请先选择项目文件夹", "warning");
		return;
	}
	if (S.streaming || S.bashRunning) {
		toast("已有任务或命令正在运行", "warning");
		return;
	}
	const card = makeBashBlock(cmdText, { live: true });
	card.outEl.textContent = "正在执行…";
	els.chat.appendChild(card.el);
	scrollBottom();
	S.bashRunning = true;
	S.liveBash = { el: card.el, outEl: card.outEl, stopBtn: card.stopBtn, command: cmdText, buf: "", syncedFromEvent: false };
	els.input.value = "";
	autosizeInput();
	hideCmdPopup();
	hideFilePopup();
	updateComposer();
	try {
		const r = await command({ type: "bash", command: cmdText });
		const d = (r && r.data) || {};
		if (S.liveBash && S.liveBash.el === card.el) {
			if (card.stopBtn) card.stopBtn.remove();
			if (!S.liveBash.syncedFromEvent) {
				if (d.output) card.outEl.textContent = d.output;
				else if (d.cancelled) card.outEl.textContent = "(已中止)";
				else if (d.exitCode != null) card.outEl.textContent = `(退出码 ${d.exitCode})`;
				else card.outEl.textContent = "(无输出)";
				if (d.truncated) {
					const note = document.createElement("div");
					note.className = "out";
					note.textContent = "… 输出已截断";
					card.el.appendChild(note);
				}
			}
		}
		refreshStats();
		refreshSessions();
	} catch (err) {
		if (card.stopBtn) card.stopBtn.remove();
		card.outEl.textContent = `执行失败：${err.message}`;
		toast(`命令执行失败：${err.message}`, "error");
	} finally {
		if (S.liveBash && S.liveBash.el === card.el) S.liveBash = null;
		S.bashRunning = false;
		updateComposer();
		scrollBottom();
	}
}

function makeNotice(text, kind = "") {
	const el = document.createElement("div");
	el.className = `notice ${kind}`;
	el.textContent = text;
	return el;
}

function appendNotice(text, kind = "") {
	els.chat.appendChild(makeNotice(text, kind));
	scrollBottom();
}

function piPathMissing() {
	return !S.piPath || S.piPath === "pi" || S.piPath === "pi.exe";
}

function appendWelcome() {
	const el = document.createElement("div");
	el.className = "welcome";
	el.innerHTML = `
		<div class="mark" aria-hidden="true">${ICON_PI_MARK}</div>
		<h1>pi Desktop</h1>
		<p>选一个项目文件夹，pi 会在里面启动。<br>它和你终端里的 pi 是同一套配置与会话。</p>`;
	const btn = document.createElement("button");
	btn.className = "btn btn-primary";
	btn.innerHTML = ICON_FOLDER + "<span>选择项目文件夹</span>";
	btn.onclick = () => els.btnPickFolder.click();
	el.appendChild(btn);
	if (piPathMissing()) {
		const warn = document.createElement("div");
		warn.className = "welcome-pi-warn";
		const msg = document.createElement("span");
		msg.textContent = "未检测到 pi CLI：可手动指定路径";
		const pickBtn = document.createElement("button");
		pickBtn.type = "button";
		pickBtn.className = "btn sm-mini-btn";
		pickBtn.textContent = "选择 pi…";
		pickBtn.onclick = () => pickAndSavePiPath();
		warn.appendChild(msg);
		warn.appendChild(pickBtn);
		el.appendChild(warn);
	}
	const kbd = document.createElement("div");
	kbd.className = "wkbd";
	kbd.innerHTML =
		"<span><kbd>Ctrl</kbd> <kbd>N</kbd> 新对话</span>" +
		"<span><kbd>Ctrl</kbd> <kbd>T</kbd> 模型</span>" +
		"<span><kbd>@</kbd> 引用文件</span>";
	el.appendChild(kbd);
	els.chat.appendChild(el);
}

/** 历史重建：get_messages 返回的全部消息。 */
function renderRebuiltMessages(messages) {
	clearChat();
	if (!messages || messages.length === 0) {
		appendNotice("新对话 · pi 会话已就绪");
		return;
	}
	let lastAssistantCards = null;
	// 超过 12 条消息的历史对话：早期消息的代码高亮延迟到进入视口时再执行
	const eagerStart = Math.max(0, messages.length - 12);
	for (let i = 0; i < messages.length; i++) {
		const msg = messages[i];
		const lazyHighlight = i < eagerStart;
		switch (msg.role) {
			case "system":
				break; // 系统消息不展示
			case "user":
				appendUserBubble(msg);
				lastAssistantCards = null;
				break;
			case "assistant": {
				const { cards } = renderAssistantFinal(msg, { lazyHighlight });
				lastAssistantCards = cards;
				break;
			}
			case "toolResult": {
				const card = lastAssistantCards && lastAssistantCards.get(msg.toolCallId);
				if (card) fillCardFromResult(card, msg);
				else appendToolResultStandalone(msg);
				break;
			}
			case "bashExecution":
				appendBashExecution(msg);
				lastAssistantCards = null;
				break;
			case "compactionSummary":
				appendNotice(`上下文已压缩（此前 ${fmtTokens(msg.tokensBefore)} tokens）`, "warn");
				break;
			case "branchSummary":
				appendNotice("分支摘要：左侧分支的上下文已并入", "warn");
				break;
			case "custom": {
				if (msg.display !== false) {
					appendNotice(`[扩展] ${msg.customType}: ${blocksToText(msg.content).slice(0, 200)}`);
				}
				break;
			}
			default:
				break; // 未知角色容错跳过
		}
	}
	scrollBottom(true);
}

// ---------------------------------------------------------------------------
// 流式渲染（事件驱动）
// ---------------------------------------------------------------------------

/** 确保存在流式助手容器。 */
function ensureLive() {
	if (S.live) return S.live;
	const root = document.createElement("div");
	root.className = "msg-assistant";
	els.chat.appendChild(root);
	S.live = { root, blocks: new Map() };
	return S.live;
}

/**
 * 流式光标：只在文本块末尾挂一个闪烁竖条，表示"还在写"。
 * 每帧 innerHTML 重建会冲掉光标，所以必须在该块渲染完成后调用。
 */
function syncStreamCaret(textEl) {
	if (!textEl) return;
	for (const el of textEl.querySelectorAll(".stream-caret")) el.remove();
	const target = textEl.lastElementChild || textEl;
	if (target.tagName === "PRE") return; // 代码块内部不挂，避免破坏 hljs 结构
	const caret = document.createElement("span");
	caret.className = "stream-caret";
	target.appendChild(caret);
}

function handleLiveUpdate(ev) {
	const live = ensureLive();
	let block = live.blocks.get(ev.contentIndex);

	switch (ev.type) {
		case "text_start": {
			const el = document.createElement("div");
			el.className = "assistant-text";
			el._buf = "";
			live.root.appendChild(el);
			block = { kind: "text", el };
			live.blocks.set(ev.contentIndex, block);
			break;
		}
		case "text_delta": {
			if (!block) {
				handleLiveUpdate({ ...ev, type: "text_start" });
				block = live.blocks.get(ev.contentIndex);
				if (!block) break;
			}
			block.el._buf += ev.delta;
			scheduleRenderText(block);
			block.el._caret = true; // 标记：本帧渲染完成后挂光标
			break;
		}
		case "text_end": {
			if (!block) {
				const el = document.createElement("div");
				el.className = "assistant-text";
				live.root.appendChild(el);
				block = { kind: "text", el };
				live.blocks.set(ev.contentIndex, block);
			}
			block.finalized = true;
			cancelScheduledText(block.el);
			block.el._buf = ev.content;
			// 结束后重渲染会清空 innerHTML，光标自然消失（先摘掉标记）
			block.el._caret = false;
			renderMarkdownInto(block.el, block.el._buf);
			break;
		}
		case "thinking_start": {
			const d = document.createElement("details");
			d.className = "thinking";
			d.dataset.live = "1";
			const summary = document.createElement("summary");
			summary.innerHTML = ICON_CHEV + ICON_THINK + "<span>思考中…</span>";
			const pre = document.createElement("pre");
			pre._buf = "";
			d.appendChild(summary);
			d.appendChild(pre);
			live.root.appendChild(d);
			block = { kind: "thinking", el: pre, details: d };
			live.blocks.set(ev.contentIndex, block);
			break;
		}
		case "thinking_delta": {
			if (!block) {
				handleLiveUpdate({ ...ev, type: "thinking_start" });
				block = live.blocks.get(ev.contentIndex);
				if (!block) break;
			}
			block.el._buf += ev.delta;
			block.el.textContent = block.el._buf;
			scrollBottom();
			break;
		}
		case "thinking_end": {
			if (!block) return;
			block.el._buf = ev.content || block.el._buf;
			block.el.textContent = block.el._buf;
			block.details.dataset.live = "";
			block.details.querySelector("summary").innerHTML = ICON_CHEV + ICON_THINK + "<span>思考</span>";
			break;
		}
		case "toolcall_start": {
			const card = createToolCard(ev.toolName, "", null);
			ensureRail(live.root).appendChild(card.el);
			S.toolCards.set(ev.id, card);
			live.blocks.set(ev.contentIndex, { kind: "toolcall", card, id: ev.id });
			break;
		}
		case "toolcall_delta": {
			// 参数流式增量：toolcall_end 会带完整 arguments，这里无需累积
			break;
		}
		case "toolcall_end": {
			if (!block) return;
			const tc = ev.toolCall || {};
			// 实时路径也采集：finalizeLive 会重跑 renderAssistantFinal，Set 保证幂等
			noteTouchedFile(tc.name || "", tc.arguments);
			const card = block.card;
			card.setSummary(argsSummary(tc.name || "", tc.arguments));
			card.setArgs(tc.arguments);
			break;
		}
		default:
			break;
	}
	scrollBottom();
}

// 流式 markdown 渲染节流
const rafIds = new WeakMap();
function cancelScheduledText(el) {
	const id = rafIds.get(el);
	if (id) {
		cancelAnimationFrame(id);
		rafIds.delete(el);
	}
}
function scheduleRenderText(block) {
	if (rafIds.get(block.el)) return;
	const id = requestAnimationFrame(() => {
		rafIds.delete(block.el);
		if (block.finalized || !block.el.isConnected) return;
		renderMarkdownInto(block.el, block.el._buf, false);
		// 重渲染会重建 innerHTML，光标必须在这之后挂
		if (block.el._caret) syncStreamCaret(block.el);
		scrollBottom();
	});
	rafIds.set(block.el, id);
}

function finalizeLive(msg) {
	const live = S.live;
	S.live = null;
	if (!live) {
		renderAssistantFinal(msg);
		scrollBottom();
		return;
	}
	for (const b of live.blocks.values()) {
		b.finalized = true;
		if (b.el) cancelScheduledText(b.el);
	}
	const near = isNearBottom();
	renderAssistantFinal(msg, { liveRoot: live.root });
	if (near) scrollBottom(true);
}

// ---------------------------------------------------------------------------
// 事件处理
// ---------------------------------------------------------------------------

function updateBashModeHint() {
	if (!els.bashBadge || !els.composerBox) return;
	const isBash = !S.streaming && !S.bashRunning && els.input.value.trimStart().startsWith("!");
	els.bashBadge.hidden = !isBash;
	els.composerBox.classList.toggle("bash-mode", isBash);
}

function updateComposer() {
	// 发送键 ⇄ 停止键（ZCode 式形态切换）
	const busy = S.streaming || S.bashRunning;
	if (busy) {
		els.btnSend.innerHTML = ICON_STOP;
		els.btnSend.classList.add("stop");
		els.btnSend.title = S.bashRunning ? "中止命令（abort_bash）" : "停止（abort）";
		els.streamDot.hidden = false;
	} else {
		els.btnSend.innerHTML = ICON_SEND;
		els.btnSend.classList.remove("stop");
		els.btnSend.title = "发送（Enter）";
		els.streamDot.hidden = true;
	}
	els.sendMode.hidden = !S.streaming;
	updateBashModeHint();
}

function handleEvent(record) {
	switch (record.type) {
		case "agent_start":
			S.streaming = true;
			updateComposer();
			break;

		case "agent_settled":
			S.streaming = false;
			S.retrying = false;
			// 中止/收尾时把还挂着的工具卡片落定，避免永远转圈
			for (const card of S.toolCards.values()) {
				card.finish({ isError: !!record.aborted, durationMs: null });
			}
			S.toolCards = new Map();
			if (record.aborted) appendNotice("已停止");
			updateComposer();
			refreshStats();
			refreshSessions();
			refreshForkMessages();
			break;

		case "message_start": {
			const msg = record.message;
			if (!msg) break;
			if (msg.role === "user") appendUserBubble(msg);
			else if (msg.role === "assistant") {
				const live = ensureLive();
			// 占位，等 message_update 填充
			} else if (msg.role === "toolResult") {
				const card = S.toolCards.get(msg.toolCallId);
				if (card) fillCardFromResult(card, msg);
				else appendToolResultStandalone(msg);
			} else if (msg.role === "bashExecution") {
				if (S.liveBash) {
					S.liveBash.syncedFromEvent = true;
					S.liveBash.outEl.textContent = msg.output || (msg.exitCode != null ? `(退出码 ${msg.exitCode})` : "");
					if (S.liveBash.stopBtn) S.liveBash.stopBtn.remove();
					if (msg.truncated) {
						const note = document.createElement("div");
						note.className = "out";
						note.textContent = "… 输出已截断";
						S.liveBash.el.appendChild(note);
					}
				} else {
					appendBashExecution(msg);
				}
			} else if (msg.role === "compactionSummary") {
				appendNotice(`上下文已压缩（此前 ${fmtTokens(msg.tokensBefore)} tokens）`, "warn");
			} else if (msg.role === "branchSummary") {
				appendNotice("分支摘要", "warn");
			}
			break;
		}

		case "bash_execution_update": {
			if (S.liveBash) {
				S.liveBash.buf += record.delta || "";
				S.liveBash.outEl.textContent = S.liveBash.buf || "正在执行…";
				S.liveBash.outEl.scrollTop = S.liveBash.outEl.scrollHeight;
				scrollBottom();
			}
			break;
		}

		case "message_update": {
			// 流式增量；最终 usage 走 message_end 的 msg.usage，这里不需要另存
			if (record.assistantMessageEvent) handleLiveUpdate(record.assistantMessageEvent);
			break;
		}

		case "message_end": {
			const msg = record.message;
			if (!msg) break;
			if (msg.role === "assistant") {
				S.lastUsage = msg.usage || null;
				finalizeLive(msg);
				renderUsageStats();
			} else if (msg.role === "toolResult") {
				const card = S.toolCards.get(msg.toolCallId);
				if (card) fillCardFromResult(card, msg);
			}
			break;
		}

		case "tool_execution_start": {
			let card = S.toolCards.get(record.toolCallId);
			if (!card) {
				// 工具执行事件先于可见 toolcall（罕见），兜底建卡片。
				// 挂到当前流式容器（而非 #chat），否则定稿重建后它会成为孤儿卡片留在消息外。
				card = createToolCard(record.toolName, argsSummary(record.toolName, record.args), record.args);
				ensureRail(S.live ? S.live.root : els.chat).appendChild(card.el);
				S.toolCards.set(record.toolCallId, card);
			}
			card.setSummary(argsSummary(record.toolName, record.args));
			break;
		}

		case "tool_execution_update": {
			const card = S.toolCards.get(record.toolCallId);
			if (card && record.partialResult) {
				const text = blocksToText(record.partialResult.content);
				card.setOutput(text);
			}
			break;
		}

		case "tool_execution_end": {
			const card = S.toolCards.get(record.toolCallId);
			if (card) {
				const text = record.result ? blocksToText(record.result.content) : "";
				card.setOutput(text);
				card.finish({ isError: !!record.isError, durationMs: record.durationMs });
				// 不在这里删卡片：后续 toolResult 消息还要复用它，回合结束（ agent_settled）统一清理
			}
			break;
		}

		case "queue_update":
			S.queue = { steering: record.steering || [], followUp: record.followUp || [] };
			renderQueue();
			break;

		case "session_info_changed":
			S.explicitName = record.name || "";
			updateTitleDisplay();
			break;

		case "thinking_level_changed":
			if (record.level) {
				S.thinkingLevel = record.level;
				renderModelPill();
			}
			break;

		case "compaction_start":
			S.compacting = true;
			appendNotice(`开始压缩上下文（${reasonText(record.reason)}）…`, "warn");
			break;

		case "compaction_end":
			S.compacting = false;
			S.compactSeq = (S.compactSeq || 0) + 1;
			if (record.aborted) appendNotice("压缩已中止", "warn");
			else if (record.errorMessage) appendNotice(`压缩失败：${record.errorMessage}`, "error");
			else if (record.result) {
				appendNotice(`压缩完成：${fmtTokens(record.result.tokensBefore)} → ~${fmtTokens(record.result.estimatedTokensAfter)} tokens`);
			}
			refreshStats();
			break;

		case "auto_retry_start":
			S.retrying = true;
			appendNotice(`请求失败，自动重试 ${record.attempt}/${record.maxAttempts}（${record.delayMs}ms 后）：${record.errorMessage || ""}`, "warn");
			break;

		case "auto_retry_end":
			S.retrying = false;
			if (record.success === false && record.finalError) {
				appendNotice(`重试失败：${record.finalError}`, "error");
			}
			break;

		case "extension_ui_request":
			handleExtUI(record);
			break;

		case "extension_error":
			toast(`扩展错误：${record.error}`, "error");
			break;

		case "response":
			// 无 id 的 response（如 parse 错误）
			if (record.success === false && record.command === "parse") {
				toast(`命令解析失败：${record.error}`, "error");
			}
			break;

		default:
			break; // turn_start/turn_end/agent_end/bash_execution_update 等不单独渲染
	}
}

function reasonText(reason) {
	return { manual: "手动", threshold: "接近上限", overflow: "上下文溢出" }[reason] || reason || "";
}

const MAX_IMAGE_BYTES = 5 * 1024 * 1024;

/** 渲染待发送图片缩略图。 */
function renderAttachments() {
	els.attachments.hidden = S.attachments.length === 0;
	els.attachments.innerHTML = "";
	S.attachments.forEach((a, i) => {
		const chip = document.createElement("div");
		chip.className = "attachment-chip";
		chip.title = a.name;
		const img = document.createElement("img");
		img.src = `data:${a.mime};base64,${a.data}`;
		const rm = document.createElement("button");
		rm.className = "attachment-remove";
		rm.textContent = "×";
		rm.title = "移除";
		rm.onclick = () => {
			S.attachments.splice(i, 1);
			renderAttachments();
		};
		chip.appendChild(img);
		chip.appendChild(rm);
		els.attachments.appendChild(chip);
	});
}

function clearAttachments() {
	S.attachments = [];
	renderAttachments();
}

/** 把 File 对象读为附件（ 图片 + 大小限制）。 */
function addFilesAsAttachments(files) {
	for (const file of files) {
		if (!file.type || !file.type.startsWith("image/")) continue;
		if (file.size > MAX_IMAGE_BYTES) {
			toast(`图片过大（ 上限 5MB） ： ${file.name}`, "warning");
			continue;
		}
		const reader = new FileReader();
		reader.onload = () => {
			const result = String(reader.result || "");
			const idx = result.indexOf(",");
			if (idx < 0) return;
			S.attachments.push({ mime: file.type, data: result.slice(idx + 1), name: file.name || "image" });
			renderAttachments();
		};
		reader.readAsDataURL(file);
	}
}

function renderQueue() {
	const items = [...S.queue.steering, ...S.queue.followUp];
	els.queueBar.hidden = items.length === 0;
	els.queueItems.innerHTML = "";
	for (const text of items) {
		const chip = document.createElement("span");
		chip.className = "queue-chip";
		chip.textContent = text;
		chip.title = text;
		els.queueItems.appendChild(chip);
	}
}

// ---------------------------------------------------------------------------
// 扩展 UI 子协议
// ---------------------------------------------------------------------------

function extRespond(record, value) {
	const resp = { type: "extension_ui_response", id: record.id, ...value };
	window.pi.sendRaw(resp);
}

async function handleExtUI(record) {
	switch (record.method) {
		case "select": {
			const r = await showModal({ title: record.title || "请选择", options: record.options || [] });
			extRespond(record, r.cancelled ? { cancelled: true } : { value: r.value });
			break;
		}
		case "confirm": {
			const r = await showModal({
				title: record.title || "确认",
				message: record.message || "",
			});
			extRespond(record, r.cancelled ? { cancelled: true } : { confirmed: !!r.confirmed });
			break;
		}
		case "input":
		case "editor": {
			const r = await showModal({
				title: record.title || (record.method === "editor" ? "编辑文本" : "输入"),
				input: { prefill: record.prefill || record.placeholder || "" },
			});
			extRespond(record, r.cancelled ? { cancelled: true } : { value: r.value });
			break;
		}
		case "notify":
			toast(record.message || "", record.notifyType || "info");
			break;
		case "setStatus":
			if (record.statusText) S.extStatuses.set(record.statusKey, record.statusText);
			else S.extStatuses.delete(record.statusKey);
			renderExtStatus();
			break;
		case "setWidget":
			if (record.widgetLines) S.extWidgets.set(record.widgetKey, record);
			else S.extWidgets.delete(record.widgetKey);
			renderExtWidgets();
			break;
		case "setTitle":
			document.title = record.title || "pi Desktop";
			break;
		case "set_editor_text":
			els.input.value = record.text || "";
			autosizeInput();
			els.input.focus();
			break;
		default:
			break; // 未支持的 fire-and-forget 方法直接忽略
	}
}

// ---------------------------------------------------------------------------
// RPC 命令
// ---------------------------------------------------------------------------

function command(cmd) {
	const timeoutMs = Number(cmd && cmd.timeoutMs);
	const p = window.pi.command(cmd);
	if (!Number.isFinite(timeoutMs) || timeoutMs <= 0) return p;
	let timer = null;
	const timeout = new Promise((_, reject) => {
		timer = setTimeout(() => reject(new Error(`命令超时：${cmd.type}`)), timeoutMs);
	});
	return Promise.race([p, timeout]).finally(() => {
		if (timer) clearTimeout(timer);
	});
}

/** 顶栏标题： 显式命名优先， 否则截取首条用户消息（ 40 字）。 */
function updateTitleDisplay() {
	if (S.explicitName) {
		els.sessionName.value = S.explicitName;
	} else {
		const trimmed = S.firstUserText ? S.firstUserText.replace(/\s+/g, " ").trim() : "";
		els.sessionName.value = trimmed
			? trimmed.slice(0, 40) + (trimmed.length > 40 ? "…" : "")
			: "";
	}
	syncTitleWidth();
}

/** 会话名输入框宽度自适应内容（ 镜像 span 测量）。 */
function syncTitleWidth() {
	els.titleMirror.textContent = els.sessionName.value || els.sessionName.placeholder;
	const w = Math.min(Math.max(els.titleMirror.offsetWidth + 18, 60), Math.floor(window.innerWidth * 0.4));
	els.sessionName.style.width = w + "px";
}
window.addEventListener("resize", syncTitleWidth);

let lastStats = null;

const RING_CIRC = 2 * Math.PI * 8; // 环形进度圈周长（ r=8）

async function refreshStats() {
	try {
		const r = await command({ type: "get_session_stats", timeoutMs: 5000 });
		const d = r.data;
		if (!d) return;
		lastStats = d;
		// 上下文用量 → 环形进度圈（ 实时跟随）
		const cu = d.contextUsage;
		if (cu && cu.contextWindow) {
			els.ctxRing.hidden = false;
			const pct = Math.min(100, Math.max(0, cu.percent ?? 0));
			els.ctxRingText.textContent = `${fmtTokens(cu.tokens)} · ${Math.round(pct)}%`;
			els.ctxRing.title = `上下文 ${fmtTokens(cu.tokens)} / ${fmtTokens(cu.contextWindow)} tokens · 点击手动压缩`;
			const arc = els.ctxRing.querySelector(".arc");
			arc.style.strokeDashoffset = String(RING_CIRC * (1 - pct / 100));
			els.ctxRing.className =
				"ctx-ring" + (pct >= 90 ? " danger" : pct >= 70 ? " warn" : "");
		} else {
			els.ctxRing.hidden = true;
		}
		// 子菜单头部： 累计 tokens
		els.mmSub.textContent = `累计 ${fmtTokens(d.tokens && d.tokens.total)} tokens`;
		renderUsageStats();
	} catch {
		/* 无会话或超时， 忽略 */
	}
}

/** 底部状态栏： 累计 token 用量（ 对应 pi TUI footer 的 ↑ ↓ R W CH）。 */
function renderUsageStats() {
	const t = lastStats && lastStats.tokens;
	if (!t || !S.cwd) {
		els.usageStats.hidden = true;
		return;
	}
	const parts = [];
	if (t.input) parts.push(`↑${fmtTokens(t.input)}`);
	if (t.output) parts.push(`↓${fmtTokens(t.output)}`);
	if (t.cacheRead) parts.push(`R${fmtTokens(t.cacheRead)}`);
	if (t.cacheWrite) parts.push(`W${fmtTokens(t.cacheWrite)}`);

	// 缓存命中率 = 最近一次请求 cacheRead / ( input + cacheRead + cacheWrite )
	if ((t.cacheRead > 0 || t.cacheWrite > 0) && S.lastUsage) {
		const denom = (S.lastUsage.input || 0) + (S.lastUsage.cacheRead || 0) + (S.lastUsage.cacheWrite || 0);
		if (denom > 0) {
			parts.push(`CH${(((S.lastUsage.cacheRead || 0) / denom) * 100).toFixed(1)}%`);
		}
	}

	if (parts.length === 0) {
		els.usageStats.hidden = true;
		return;
	}
	els.usageStats.hidden = false;
	els.usageStats.textContent = parts.join(" ");
	els.usageStats.title = [
		t.input ? `输入 ↑ ${t.input.toLocaleString()} tokens` : null,
		t.output ? `输出 ↓ ${t.output.toLocaleString()} tokens` : null,
		t.cacheRead ? `缓存读 R ${t.cacheRead.toLocaleString()}` : null,
		t.cacheWrite ? `缓存写 W ${t.cacheWrite.toLocaleString()}` : null,
	].filter(Boolean).join("\n");
}

// ---------------------------------------------------------------------------
// 模型子菜单开合
// ---------------------------------------------------------------------------

function openModelMenu() {
	S.mmFilter = "";
	// 高亮从当前选中模型开始，而不是固定第一行
	S.mmHighlight = Math.max(0, S.models.findIndex((m) => S.model && m.provider === S.model.provider && m.id === S.model.id));
	els.mmSearch.value = "";
	buildModelMenu();
	els.modelMenu.hidden = false;
	refreshStats();
	els.mmSearch.focus();
}

function closeModelMenu() {
	els.modelMenu.hidden = true;
}

function toggleModelMenu() {
	if (els.modelMenu.hidden) openModelMenu();
	else closeModelMenu();
}

els.modelPill.addEventListener("click", () => {
	if (!els.modelPill.disabled) toggleModelMenu();
});

// 点击菜单外关闭
document.addEventListener("mousedown", (e) => {
	if (els.modelMenu.hidden) return;
	if (!els.modelMenu.contains(e.target) && !els.modelPill.contains(e.target)) {
		closeModelMenu();
	}
});

async function setModel(provider, modelId) {
	try {
		const r = await command({ type: "set_model", provider, modelId, timeoutMs: 10000 });
		if (r.data) S.model = r.data;
		// 键盘高亮跟随新选中的模型（过滤态下对可见列表取索引）
		const newIdx = visibleModels().findIndex((m) => S.model && m.provider === S.model.provider && m.id === S.model.id);
		if (newIdx >= 0) S.mmHighlight = newIdx;
		toast(`模型已切换：${S.model ? S.model.name || S.model.id : modelId}`);
		const lvR = await command({ type: "get_available_thinking_levels", timeoutMs: 10000 });
		S.thinkingLevels = (lvR.data && lvR.data.levels) || [];
		renderModelPill();
		buildModelMenu();
	} catch (err) {
		toast(`切换模型失败：${err.message}`, "error");
		renderModelPill();
	}
}

// 思考档位应用（chips 点击 / ←→ 键）：菜单保持打开，胶囊与列表同步
async function setThinkingLevel(lv) {
	try {
		await command({ type: "set_thinking_level", level: lv, timeoutMs: 10000 });
		S.thinkingLevel = lv;
		renderModelPill();
		buildModelMenu();
	} catch (err) {
		toast(`设置思考强度失败：${err.message}`, "error");
		renderModelPill();
	}
}

/** quick-switcher 的过滤：名称/ID/provider 任一命中即保留。 */
function visibleModels() {
	const q = (S.mmFilter || "").trim().toLowerCase();
	if (!q) return S.models;
	return S.models.filter((m) =>
		`${m.name || ""} ${m.id} ${m.provider || ""}`.toLowerCase().includes(q));
}

els.mmSearch.addEventListener("input", () => {
	S.mmFilter = els.mmSearch.value;
	S.mmHighlight = 0;
	buildModelMenu();
});

els.mmSearch.addEventListener("keydown", (e) => {
	const visible = visibleModels();
	if (e.key === "ArrowDown" || e.key === "ArrowUp") {
		e.preventDefault();
		if (!visible.length) return;
		const n = visible.length;
		S.mmHighlight = (S.mmHighlight + (e.key === "ArrowDown" ? 1 : -1) + n) % n;
		buildModelMenu();
	} else if (e.key === "ArrowLeft" || e.key === "ArrowRight") {
		if (!S.thinkingLevels.length) return;
		e.preventDefault();
		const idx = S.thinkingLevels.indexOf(S.thinkingLevel);
		const cur = idx < 0 ? S.thinkingLevels.length - 1 : idx;
		const next = S.thinkingLevels[Math.max(0, Math.min(S.thinkingLevels.length - 1, cur + (e.key === "ArrowRight" ? 1 : -1)))];
		if (next !== S.thinkingLevel) setThinkingLevel(next);
	} else if (e.key === "Enter") {
		e.preventDefault();
		const m = visible[S.mmHighlight];
		if (m) {
			setModel(m.provider, m.id);
			closeModelMenu();
			els.input.focus();
		}
	} else if (e.key === "Escape") {
		e.preventDefault();
		e.stopPropagation();
		closeModelMenu();
		els.input.focus();
	}
});

// Ctrl+T 打开面板并聚焦搜索框（↑↓ 选模型、←→ 调思考）
document.addEventListener("keydown", (e) => {
	if (!els.modalOverlay.hidden) return;
	// Ctrl+K 命令面板（打开时不重复触发，交给面板内部处理按键）
	if (e.ctrlKey && !e.shiftKey && !e.altKey && e.key.toLowerCase() === "k") {
		e.preventDefault();
		if (els.paletteOverlay.hidden) openPalette();
		else closePalette();
		return;
	}
	if (!els.paletteOverlay.hidden) return;
	if (e.ctrlKey && !e.shiftKey && !e.altKey && e.key.toLowerCase() === "t") {
		e.preventDefault();
		if (els.modelPill.disabled) return;
		openModelMenu();
		els.mmSearch.focus();
	}
	// Ctrl+D 切换审查视图
	if (e.ctrlKey && !e.shiftKey && !e.altKey && e.key.toLowerCase() === "d") {
		e.preventDefault();
		setView(S.diffView ? "chat" : "diff");
	}
	// Ctrl+E 切换文件树
	if (e.ctrlKey && !e.shiftKey && !e.altKey && e.key.toLowerCase() === "e") {
		e.preventDefault();
		setView(els.treeView.hidden ? "tree" : "chat");
	}
});

// 附件按钮： 宿主文件对话框选图
els.btnAttach.addEventListener("click", async () => {
	try {
		const imgs = await window.pi.pickImages();
		if (imgs && imgs.length) {
			for (const a of imgs) S.attachments.push(a);
			renderAttachments();
		}
	} catch (err) {
		toast(`选择图片失败： ${err.message}`, "error");
	}
});

// 粘贴图片
els.input.addEventListener("paste", (e) => {
	const files = [...((e.clipboardData && e.clipboardData.files) || [])];
	if (files.some((f) => f.type.startsWith("image/"))) {
		e.preventDefault();
		addFilesAsAttachments(files);
	}
});

// 拖拽图片到输入区
const composerBox = $("#composer-box");
composerBox.addEventListener("dragover", (e) => e.preventDefault());
composerBox.addEventListener("drop", (e) => {
	e.preventDefault();
	const files = [...((e.dataTransfer && e.dataTransfer.files) || [])];
	if (files.length) addFilesAsAttachments(files);
});

// ---------------------------------------------------------------------------
// 设置面板（左下角悬浮）
// ---------------------------------------------------------------------------

function renderSettings() {
	els.setAutoCompact.checked = !!S.settings.autoCompaction;
	for (const [container, cur] of [
		[els.setSteerMode, S.settings.steeringMode],
		[els.setFollowMode, S.settings.followUpMode],
		[els.setApprovalMode, S.approvalMode],
		[els.setThemeMode, S.themeMode],
	]) {
		container.querySelectorAll("button[data-v]").forEach((b) => {
			b.classList.toggle("on", b.dataset.v === cur);
		});
	}
	// 标签已在 .sm-path .k 里，这里只填值
	els.setAppVersion.textContent = S.appVersion || "?";
	els.setPiPath.textContent = (S.piVersion ? `${S.piVersion} · ` : "") + (S.piPath || "未找到");
	els.setPiPath.title = S.piPath;
	els.btnResetPi.hidden = !S.piPathConfigured;
	els.setSessionsDir.textContent = S.sessionsRoot;
	els.setSessionsDir.title = S.sessionsRoot;
	els.btnOpenSession.disabled = !S.sessionFile;
}

async function applyPiPathConfig(path) {
	try {
		const effective = await window.pi.setPiPath(path);
		S.piPathConfigured = (await window.pi.getPiPathConfig().catch(() => "")) || "";
		S.piPath = effective || "";
		S.piVersion = "";
		renderSettings();
		if (!piPathMissing()) {
			toast(path ? `已保存 pi 路径：${S.piPath}` : `已恢复自动探测：${S.piPath}`);
			window.pi.getPiVersion()
				.then((v) => {
					S.piVersion = v || "";
					checkPiVersion();
					if (!els.settingsMenu.hidden) renderSettings();
				})
				.catch(() => {});
		} else {
			toast("未检测到可用的 pi 可执行文件", "warning");
		}
		if (els.chat.querySelector(".welcome")) {
			clearChat();
			appendWelcome();
		} else if (!piPathMissing() && S.sessionMeta && S.connect.status === "failed") {
			closeSettingsMenu();
			startProject(S.sessionMeta.cwd, S.sessionMeta.sessionPath);
		}
	} catch (err) {
		toast(`保存 pi 路径失败：${err.message}`, "error");
	}
}

async function pickAndSavePiPath() {
	try {
		const picked = await window.pi.pickPi();
		if (picked) await applyPiPathConfig(picked);
	} catch (err) {
		toast(`选择 pi 失败：${err.message}`, "error");
	}
}

async function buildSettingsMenu() {
	try {
		S.approvalMode = (await window.pi.getApprovalMode()) || "off";
	} catch {
		/* 忽略 */
	}
	renderSettings();
}

function openSettingsMenu() {
	buildSettingsMenu();
	els.settingsMenu.hidden = false;
}

function closeSettingsMenu() {
	els.settingsMenu.hidden = true;
}

els.btnSettings.addEventListener("click", () => {
	if (els.settingsMenu.hidden) {
		// 浮层互斥：打开设置时收起其他浮动面板，避免叠在一起
		els.titleMenu.hidden = true;
		closeModelMenu();
		openSettingsMenu();
	} else {
		closeSettingsMenu();
	}
});

document.addEventListener("mousedown", (e) => {
	if (els.settingsMenu.hidden) return;
	if (!els.settingsMenu.contains(e.target) && !els.btnSettings.contains(e.target)) {
		closeSettingsMenu();
	}
});

els.setAutoCompact.addEventListener("change", async () => {
	try {
		await command({ type: "set_auto_compaction", enabled: els.setAutoCompact.checked, timeoutMs: 10000 });
		S.settings.autoCompaction = els.setAutoCompact.checked;
	} catch (err) {
		toast(`设置自动压缩失败：${err.message}`, "error");
		renderSettings();
	}
});

// 分段选择（插话/完成后发送的送达方式）
for (const [container, cmdType, key] of [
	[els.setSteerMode, "set_steering_mode", "steeringMode"],
	[els.setFollowMode, "set_follow_up_mode", "followUpMode"],
]) {
	container.addEventListener("click", async (e) => {
		const btn = e.target.closest("button[data-v]");
		if (!btn || btn.dataset.v === S.settings[key]) return;
		try {
			await command({ type: cmdType, mode: btn.dataset.v, timeoutMs: 10000 });
			S.settings[key] = btn.dataset.v;
			renderSettings();
		} catch (err) {
			toast(`设置失败：${err.message}`, "error");
		}
	});
}

/** 打开 pi 配置目录（设置面板 + 标题栏菜单共用）。 */
async function openPiConfig() {
	const err = await window.pi.openPiConfig();
	if (err) toast(`打开失败：${err}`, "error");
}

/** 打开当前会话所在文件夹（设置面板 + 标题栏菜单共用）。 */
async function openSessionDir() {
	if (!S.sessionFile) {
		toast("当前没有会话文件", "warning");
		return;
	}
	const sep = Math.max(S.sessionFile.lastIndexOf("\\"), S.sessionFile.lastIndexOf("/"));
	const err = await window.pi.openPath(S.sessionFile.slice(0, sep));
	if (err) toast(`打开失败：${err}`, "error");
}

els.setApprovalMode.addEventListener("click", async (e) => {
	const btn = e.target.closest("button[data-v]");
	if (!btn || btn.dataset.v === S.approvalMode) return;
	try {
		await window.pi.setApprovalMode(btn.dataset.v);
		S.approvalMode = btn.dataset.v;
		renderSettings();
		toast("工具审批已保存，新会话生效（ 换会话/重启后应用）");
	} catch (err) {
		toast(`保存失败：${err.message}`, "error");
	}
});

els.setThemeMode.addEventListener("click", (e) => {
	const btn = e.target.closest("button[data-v]");
	if (!btn || btn.dataset.v === S.themeMode) return;
	localStorage.setItem("pi-theme", btn.dataset.v);
	applyTheme(btn.dataset.v);
});

els.btnPickPi.addEventListener("click", pickAndSavePiPath);
els.btnResetPi.addEventListener("click", () => applyPiPathConfig(""));

els.btnOpenConfig.addEventListener("click", openPiConfig);
els.btnOpenSession.addEventListener("click", openSessionDir);
els.btnOpenLog.addEventListener("click", () => {
	window.pi.openLog().catch((err) => toast(`打开日志失败：${err.message}`, "error"));
});
els.btnCopyDiagnostics.addEventListener("click", copyDiagnostics);

// ---------------------------------------------------------------------------
// 自绘标题栏：窗口控制、会话菜单、项目切换、侧栏开关
// ---------------------------------------------------------------------------

els.winMin.addEventListener("click", () => window.pi.windowControl("minimize"));
els.winMax.addEventListener("click", () => window.pi.windowControl("maximize"));
els.winClose.addEventListener("click", () => window.pi.windowControl("close"));

// 顶栏文件夹图标： 悬停显路径（ title）， 点击资源管理器打开工作目录
els.topbarFolder.addEventListener("click", () => {
	if (!S.cwd) {
		toast("请先选择项目文件夹", "warning");
		return;
	}
	window.pi.openPath(S.cwd).then((err) => err && toast(`打开失败： ${err}`, "error"));
});

els.btnTitleMenu.addEventListener("click", () => {
	els.titleMenu.hidden = !els.titleMenu.hidden;
	// 浮层互斥：打开会话菜单时收起设置与模型面板
	if (!els.titleMenu.hidden) {
		closeSettingsMenu();
		closeModelMenu();
	}
});

els.tmNewChat.addEventListener("click", () => {
	els.titleMenu.hidden = true;
	els.btnNewChat.click();
});
els.tmFork.addEventListener("click", () => {
	els.titleMenu.hidden = true;
	openForkPicker();
});
els.tmRename.addEventListener("click", () => {
	els.titleMenu.hidden = true;
	if (els.sessionName.disabled) {
		toast("请先选择项目文件夹", "warning");
		return;
	}
	els.sessionName.focus();
	els.sessionName.select();
});
els.tmExport.addEventListener("click", async () => {
	els.titleMenu.hidden = true;
	if (!S.cwd) {
		toast("请先选择项目文件夹", "warning");
		return;
	}
	const base = (S.explicitName || S.firstUserText || "pi-session").replace(/\s+/g, " ").trim().slice(0, 60) || "pi-session";
	try {
		const path = await window.pi.pickExportPath(base);
		if (!path) return;
		const r = await command({ type: "export_html", outputPath: path, timeoutMs: 30000 });
		const out = (r && r.data && r.data.path) || path;
		toast(`已导出：${tildify(out)}`, "info", 7000);
	} catch (err) {
		toast(`导出失败：${err.message}`, "error");
	}
});
els.tmOpenSessionDir.addEventListener("click", () => {
	els.titleMenu.hidden = true;
	openSessionDir();
});
els.tmOpenConfig.addEventListener("click", () => {
	els.titleMenu.hidden = true;
	openPiConfig();
});

// 点击其他区域关闭顶栏菜单
document.addEventListener("mousedown", (e) => {
	if (!els.titleMenu.hidden && !els.titleMenu.contains(e.target) && !els.btnTitleMenu.contains(e.target)) {
		els.titleMenu.hidden = true;
	}
});

// 侧栏显示/隐藏（持久化）
function applySidebarHidden(hidden) {
	document.getElementById("app").classList.toggle("side-hidden", hidden);
	els.btnToggleSidebar.classList.toggle("on", hidden);
}
els.btnToggleSidebar.addEventListener("click", () => {
	const hidden = !document.getElementById("app").classList.contains("side-hidden");
	applySidebarHidden(hidden);
	localStorage.setItem("side-hidden", hidden ? "1" : "");
});
applySidebarHidden(localStorage.getItem("side-hidden") === "1");

// ---- 审查视图绑定 ----
els.btnDiffView.addEventListener("click", () => setView(S.diffView ? "chat" : "diff"));
els.dvRefresh.addEventListener("click", () => { S.diffOpen.clear(); refreshDiff(); });
els.dvOnlySession.addEventListener("change", () => {
	S.diffOnlySession = els.dvOnlySession.checked;
	renderDiffFiles();
});
els.dvOnlySession.checked = false;

// ---- 文件树绑定 ----
els.btnTreeView.addEventListener("click", () => setView(els.treeView.hidden ? "tree" : "chat"));
els.tvRefresh.addEventListener("click", () => { S.treeOpen.clear(); closeTreePreview(); refreshTree(); });
els.tvPreviewClose.addEventListener("click", closeTreePreview);
els.tvPreviewQuote.addEventListener("click", () => quoteTreePath(S.treePreviewPath));

const THINKING_LABELS = { off: "关闭", minimal: "极低", low: "低", medium: "中", high: "高", xhigh: "极高", max: "最高" };
const thinkLabel = (lv) => THINKING_LABELS[lv] || lv;

/** 更新输入框底栏的模型胶囊（名称 + 思考级别）。 */
function renderModelPill() {
	if (S.model) {
		els.modelPillName.textContent = S.model.name || S.model.id;
		els.modelPill.disabled = false;
	} else {
		els.modelPillName.textContent = "未选择模型";
		els.modelPill.disabled = S.models.length === 0;
	}
	renderThinking();
}

/** 同步思考强度：胶囊文字 + 面板 chips 高亮。 */
function renderThinking() {
	const levels = S.thinkingLevels;
	if (levels.length && levels.includes(S.thinkingLevel)) {
		els.modelPillThinking.hidden = false;
		els.modelPillThinking.textContent = thinkLabel(S.thinkingLevel);
	} else if (levels.length) {
		S.thinkingLevel = levels[levels.length - 1];
		els.modelPillThinking.hidden = false;
		els.modelPillThinking.textContent = thinkLabel(S.thinkingLevel);
	} else {
		els.modelPillThinking.hidden = true;
	}
	if (!els.modelMenu.hidden) buildModelMenu();
}



/** 构建模型面板：搜索过滤 + 键盘高亮 + 选中行展开思考 chips。 */
function buildModelMenu() {
	const visible = visibleModels();
	els.mmModels.innerHTML = "";
	if (visible.length === 0) {
		const hint = document.createElement("div");
		hint.className = "mm-empty";
		hint.textContent = (S.mmFilter || "").trim() ? "无匹配模型" : "无可用模型";
		els.mmModels.appendChild(hint);
		return;
	}
	if (S.mmHighlight >= visible.length) S.mmHighlight = 0;
	visible.forEach((m, i) => {
		const isSel = S.model && m.provider === S.model.provider && m.id === S.model.id;
		const row = document.createElement("div");
		row.className = "mm-row" + (isSel ? " sel" : "") + (i === S.mmHighlight ? " hl" : "");
		const name = document.createElement("span");
		name.className = "mm-name";
		name.textContent = m.name || m.id;
		row.appendChild(name);
		if (m.provider) {
			const tag = document.createElement("span");
			tag.className = "m-tag";
			tag.textContent = m.provider;
			row.appendChild(tag);
		}
		const ctx = document.createElement("span");
		ctx.className = "mm-ctx";
		ctx.textContent = m.contextWindow ? fmtTokens(m.contextWindow) : "—";
		row.appendChild(ctx);
		const check = document.createElement("span");
		check.className = "m-check";
		check.textContent = "✓";
		row.appendChild(check);
		row.title = `${m.provider}/${m.id}`;
		row.onclick = () => {
			setModel(m.provider, m.id);
			closeModelMenu();
			els.input.focus();
		};
		els.mmModels.appendChild(row);
		// 选中模型行内嵌思考档位 chips（点击即改，菜单保持打开）
		if (isSel && S.thinkingLevels.length) {
			const sub = document.createElement("div");
			sub.className = "mm-think";
			const lbl = document.createElement("span");
			lbl.className = "mm-think-label";
			lbl.textContent = "思考";
			sub.appendChild(lbl);
			const chipsWrap = document.createElement("div");
			chipsWrap.className = "mm-chips";
			for (const lv of S.thinkingLevels) {
				const chip = document.createElement("button");
				chip.type = "button";
				chip.className = "mm-chip" + (lv === S.thinkingLevel ? " cur" : "");
				chip.textContent = thinkLabel(lv);
				chip.onclick = () => setThinkingLevel(lv);
				chipsWrap.appendChild(chip);
			}
			sub.appendChild(chipsWrap);
			els.mmModels.appendChild(sub);
		}
	});
	const hl = els.mmModels.querySelector(".mm-row.hl");
	if (hl) hl.scrollIntoView({ block: "nearest" });
}

async function openCompactPrompt() {
	if (!S.cwd || S.connect.status !== "ready") {
		toast("请先打开项目文件夹", "warning");
		return;
	}
	if (S.streaming || S.bashRunning) {
		toast("请等待当前生成或命令结束后再压缩", "warning");
		return;
	}
	if (S.compacting) {
		toast("上下文压缩正在进行中", "info");
		return;
	}
	const r = await showModal({
		title: "压缩上下文",
		message: "可填写需要重点保留的内容（留空直接按 Enter 执行默认压缩）：",
		input: { prefill: "" },
	});
	if (r.cancelled) return;
	const custom = (r.value || "").trim();
	const seqBefore = S.compactSeq || 0;
	try {
		await command({
			type: "compact",
			...(custom ? { customInstructions: custom } : {}),
			timeoutMs: 60000,
		});
	} catch (err) {
		// 若 pi 已发过 compaction_end（内置 appendNotice 报错），不重复弹 toast
		if ((S.compactSeq || 0) === seqBefore) {
			toast(`压缩失败：${err.message}`, "error");
		}
	}
}

els.ctxRing.addEventListener("click", openCompactPrompt);

async function rebuildFromState() {
	try {
		const [stateR, msgsR] = await Promise.all([
			command({ type: "get_state", timeoutMs: 10000 }),
			command({ type: "get_messages", timeoutMs: 10000 }),
		]);
		const st = stateR.data || {};
		S.sessionFile = st.sessionFile || null;
		S.model = st.model || null;
		S.streaming = !!st.isStreaming;
		S.compacting = !!st.isCompacting;
		S.settings = {
			autoCompaction: st.autoCompactionEnabled !== undefined ? !!st.autoCompactionEnabled : true,
			steeringMode: st.steeringMode || "one-at-a-time",
			followUpMode: st.followUpMode || "one-at-a-time",
		};
		S.explicitName = st.sessionName || "";
		els.sessionName.disabled = false;

		renderRebuiltMessages((msgsR.data && msgsR.data.messages) || []);
		if (!S.streaming) S.toolCards.clear();
		updateTitleDisplay();

		const modelsR = await command({ type: "get_available_models", timeoutMs: 10000 });
		S.models = (modelsR.data && modelsR.data.models) || [];
		if (S.model) {
			// get_state 里的 model 与列表对齐
			const match = S.models.find((m) => m.provider === S.model.provider && m.id === S.model.id);
			S.model = match || S.model;
		} else if (S.models.length) {
			S.model = S.models[0];
		}
		renderModelPill();

		const lvR = await command({ type: "get_available_thinking_levels", timeoutMs: 10000 });
		S.thinkingLevels = (lvR.data && lvR.data.levels) || [];
		if (st.thinkingLevel) S.thinkingLevel = st.thinkingLevel;
		renderThinking();
		buildModelMenu();

		const cmdR = await command({ type: "get_commands", timeoutMs: 10000 });
		S.commandsCache = (cmdR.data && cmdR.data.commands) || [];

		updateComposer();
		refreshStats();
		refreshSessions();
		refreshForkMessages();
	} catch (err) {
		appendNotice(`获取会话状态失败：${err.message}`, "error");
	}
}

// ---------------------------------------------------------------------------
// 会话生命周期 + 启动就绪探针
// ---------------------------------------------------------------------------

const CONNECT_TOTAL_MS = 10000;
const CONNECT_TRY_MS = 1200;
const CONNECT_INTERVAL_MS = 750;
const delay = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

function setConnectState(status, text) {
	S.connect.status = status;
	document.body.dataset.piStatus = status;
	if (status === "connecting") {
		els.bootText.textContent = text || "正在连接 pi…";
		els.bootOverlay.hidden = false;
	} else {
		els.bootOverlay.hidden = true;
	}
}

function failConnect(message, stderrTail = "") {
	setConnectState("failed");
	setUiSessionActive(false);
	showBanner(message, stderrTail);
}

/** 每 750ms 发一次 get_state， 10 秒内任一次成功即就绪。 */
async function probeReady(seq) {
	const deadline = Date.now() + CONNECT_TOTAL_MS;
	while (Date.now() < deadline) {
		if (seq !== S.connect.seq) return false;
		try {
			const r = await command({ type: "get_state", timeoutMs: CONNECT_TRY_MS });
			if (r && seq === S.connect.seq) return true;
		} catch {
			/* pi 尚未响应， 继续探测 */
		}
		if (seq !== S.connect.seq) return false;
		await delay(CONNECT_INTERVAL_MS);
	}
	return false;
}

function setUiSessionActive(active) {
	els.btnNewChat.disabled = !active;
	els.btnSend.disabled = !active;
	els.input.disabled = !active;
	els.sessionName.disabled = !active;
	els.modelPill.disabled = !active || S.models.length === 0;
	if (!active) {
		els.ctxRing.hidden = true;
		els.usageStats.hidden = true;
		closeModelMenu();
		renderModelPill();
	}
}

async function activateSession(cwd, sessionPath) {
	const canHotSwitch = !!sessionPath &&
		S.connect.status === "ready" &&
		normPath(cwd) === normPath(S.cwd) &&
		!S.streaming &&
		!S.bashRunning;
	if (!canHotSwitch) {
		return startProject(cwd, sessionPath);
	}
	const seq = ++S.connect.seq;
	try {
		const r = await command({ type: "switch_session", sessionPath, timeoutMs: 10000 });
		if (seq !== S.connect.seq) return;
		if (r.data && r.data.cancelled) {
			toast("切换会话被扩展取消", "warning");
			return;
		}
		S.sessionMeta = { cwd, sessionPath };
		S.firstUserText = null;
		S.explicitName = "";
		clearChat();
		await rebuildFromState();
		if (seq !== S.connect.seq) return;
		appendNotice(`已切换会话 · ${tildify(sessionPath)}`);
		if (S.diffView) refreshDiff();
		els.input.focus();
	} catch {
		if (seq === S.connect.seq) {
			return startProject(cwd, sessionPath);
		}
	}
}

async function startProject(cwd, sessionPath = null, { isRetry = false } = {}) {
	const retry = isRetry ? S.connect.retry + 1 : 0;
	const seq = ++S.connect.seq;
	S.connect = { status: "connecting", seq, retry };
	S.sessionMeta = { cwd, sessionPath };
	S.switchingSession = true;
	els.banner.hidden = true;
	setConnectState("connecting", retry > 0 ? "pi 提前退出，正在重试…" : "正在连接 pi…");
	setUiSessionActive(false);
	S.firstUserText = null;
	S.explicitName = "";
	try {
		await window.pi.startSession({ cwd, sessionPath });
	} catch (err) {
		if (seq === S.connect.seq) failConnect(`启动会话失败：${err.message}`);
		return;
	} finally {
		if (seq === S.connect.seq) S.switchingSession = false;
	}
	if (seq !== S.connect.seq) return;

	S.cwd = cwd;
	S.files = null;
	S.filesAt = 0;
	S.filesCwd = null;
	S.filesLoading = false;
	hideFilePopup();
	els.topbarFolder.title = tildify(cwd) || "未选择项目";
	clearChat();

	const ok = await probeReady(seq);
	if (seq !== S.connect.seq) return;
	if (!ok) {
		failConnect("pi 未在 10 秒内响应。\n请确认 pi 可正常启动、扩展加载无报错，或查看 native-log.txt。");
		return;
	}

	await rebuildFromState();
	if (seq !== S.connect.seq) return;
	setConnectState("ready");
	setUiSessionActive(true);
	appendNotice(`pi 已连接${sessionPath ? "" : "（ 自动继续该目录最近的会话）"} · ${tildify(cwd)}`);
	await renderRecents();
	if (S.diffView) refreshDiff();
	if (!els.treeView.hidden) {
		setView("tree");
	} else if (S.watchOn && S.watchRoot && S.watchRoot !== S.cwd) {
		S.watchOn = false;
		S.watchRoot = null;
		window.pi.filesWatch(false).catch(() => {});
	}
	els.input.focus();
}

function showBanner(text, stderrTail) {
	els.banner.hidden = false;
	els.bannerText.textContent = stderrTail
		? `${text}\n\n── stderr ──\n${stderrTail}`
		: text;
}

els.btnBannerClose.addEventListener("click", () => { els.banner.hidden = true; });
els.btnBannerRestart.addEventListener("click", async () => {
	if (S.sessionMeta) await startProject(S.sessionMeta.cwd, S.sessionMeta.sessionPath);
});

// ---------------------------------------------------------------------------
// 侧栏
// ---------------------------------------------------------------------------

async function renderRecents() {
	const recents = await window.pi.getRecents();
	els.recentsList.innerHTML = "";
	for (const r of recents) {
		const el = document.createElement("div");
		el.className = "recent-item" + (normPath(r.path) === normPath(S.cwd) ? " active" : "");
		el.dataset.path = r.path;
		el.textContent = basename(r.path);
		el.title = tildify(r.path);
		el.onclick = () => startProject(r.path);
		els.recentsList.appendChild(el);
	}
}

async function refreshSessions() {
	if (!S.cwd) return;
	const list = await window.pi.listSessions(S.cwd);
	// 只列当前选中文件夹的会话（其他项目的会话不在侧栏混合显示）
	const current = list
		.filter((s) => normPath(s.cwd) === normPath(S.cwd))
		.sort((a, b) => b.mtime - a.mtime);

	els.sessionsList.innerHTML = "";
	const hasCurrent = !!S.sessionFile && current.some((s) => normPath(s.file) === normPath(S.sessionFile));
	// 当前会话尚未落盘（ 新项目/新建对话）时， 用占位项标出选中态
	if (!hasCurrent) {
		const el = document.createElement("div");
		el.className = "session-item active current";
		const title = document.createElement("div");
		title.className = "title";
		title.textContent = S.explicitName || S.firstUserText || "新对话";
		title.title = title.textContent;
		const meta = document.createElement("div");
		meta.className = "meta";
		meta.textContent = "当前";
		el.appendChild(title);
		el.appendChild(meta);
		els.sessionsList.appendChild(el);
	}
	if (current.length === 0) {
		return;
	}

	const makeItem = (s) => {
		const el = document.createElement("div");
		el.className = "session-item" + (normPath(s.file) === normPath(S.sessionFile) ? " active" : "");
		el.dataset.file = s.file;
		el.dataset.cwd = s.cwd;
		const title = document.createElement("div");
		title.className = "title";
		title.textContent = s.name || s.snippet;
		title.title = s.name || s.snippet;
		const meta = document.createElement("div");
		meta.className = "meta";
		meta.textContent = relTime(s.mtime);
		meta.title = `${tildify(s.cwd)}\n${tildify(s.file)}`;
		el.appendChild(title);
		el.appendChild(meta);
		el.onclick = () => activateSession(s.cwd, s.file);
		els.sessionsList.appendChild(el);
	};

	for (const s of current) makeItem(s);
}

// ---------------------------------------------------------------------------
// 右键菜单（项目移除 / 会话删除）
// ---------------------------------------------------------------------------

function closeCtxMenu() {
	els.ctxMenu.hidden = true;
}

function openCtxMenu(x, y, items) {
	els.ctxMenu.innerHTML = "";
	for (const it of items) {
		if (it.sep) {
			const sep = document.createElement("div");
			sep.className = "ctx-sep";
			els.ctxMenu.appendChild(sep);
			continue;
		}
		const btn = document.createElement("button");
		btn.type = "button";
		btn.className = "ctx-item" + (it.danger ? " danger" : "");
		btn.textContent = it.label;
		btn.disabled = !!it.disabled;
		if (it.action) btn.onclick = () => { closeCtxMenu(); it.action(); };
		els.ctxMenu.appendChild(btn);
	}
	els.ctxMenu.hidden = false;
	const r = els.ctxMenu.getBoundingClientRect();
	els.ctxMenu.style.left = `${Math.max(6, Math.min(x, innerWidth - r.width - 8))}px`;
	els.ctxMenu.style.top = `${Math.max(6, Math.min(y, innerHeight - r.height - 8))}px`;
}

function copyTextRaw(text) {
	try {
		const ta = document.createElement("textarea");
		ta.value = text ?? "";
		ta.style.cssText = "position:fixed;left:-9999px;top:0;opacity:0";
		document.body.appendChild(ta);
		ta.select();
		const ok = document.execCommand("copy");
		ta.remove();
		return ok;
	} catch {
		return false;
	}
}

function makeCopyButton(getText, { cls = "", title = "复制", textLabel = "" } = {}) {
	const btn = document.createElement("button");
	btn.type = "button";
	btn.className = `copy-btn ${cls}`.trim();
	btn.title = title;
	btn.setAttribute("aria-label", title);
	const setState = (copied) => {
		btn.classList.toggle("copied", copied);
		btn.innerHTML = (copied ? ICON_CHECK : ICON_COPY) +
			(textLabel ? `<span>${copied ? "已复制" : textLabel}</span>` : "");
	};
	setState(false);
	let timer = null;
	btn.addEventListener("click", (e) => {
		e.stopPropagation();
		if (!copyTextRaw(getText())) {
			toast("复制失败", "error");
			return;
		}
		setState(true);
		if (timer) clearTimeout(timer);
		timer = setTimeout(() => { timer = null; setState(false); }, 1500);
	});
	return btn;
}

function copyToClipboard(text, message = "路径已复制") {
	if (copyTextRaw(text)) toast(message);
	else toast("复制失败", "error");
}

function copyDiagnostics() {
	const lines = [
		`pi Desktop ${S.appVersion || "?"}`,
		`pi: ${S.piPath || "未找到"}${S.piVersion ? " (" + S.piVersion + ")" : ""}`,
		`sessions: ${S.sessionsRoot || "?"}`,
		`log: ${S.logPath || "?"}`,
		`window: ${innerWidth}x${innerHeight}`,
		`UA: ${navigator.userAgent}`,
	];
	copyToClipboard(lines.join("\n"), "诊断信息已复制");
}

function openContainingFolder(file) {
	const sep = Math.max(file.lastIndexOf("\\"), file.lastIndexOf("/"));
	const dir = sep > 0 ? file.slice(0, sep) : file;
	window.pi.openPath(dir).then((err) => err && toast(`打开失败：${err}`, "error"));
}

async function renameCurrentSession(prefill) {
	const ans = await showModal({ title: "重命名会话", input: { prefill: prefill || "" } });
	if (!ans || ans.cancelled) return;
	const name = (ans.value || "").trim();
	if (!name) return toast("名称不能为空", "warning");
	try {
		await command({ type: "set_session_name", name, timeoutMs: 10000 });
		S.explicitName = name;
		updateTitleDisplay();
		await refreshSessions();
		toast("会话已重命名");
	} catch (err) {
		toast(`重命名失败：${err.message}`, "error");
	}
}

async function removeProjectFromList(path) {
	const ans = await showModal({
		title: "从项目列表移除",
		message: `${tildify(path)}\n\n仅从侧栏的项目列表移除，不会删除磁盘文件夹。`,
	});
	if (!ans.confirmed) return;
	try {
		await window.pi.removeRecent(path);
		await renderRecents();
		toast("已从项目列表移除");
	} catch (err) {
		toast(`移除失败：${err.message}`, "error");
	}
}

async function deleteSessionFile(file, title, isActive) {
	const ans = await showModal({
		title: "删除会话",
		message: `${title}\n${tildify(file)}\n\n会话文件将被永久删除，不可恢复。`,
	});
	if (!ans.confirmed) return;
	try {
		// 当前会话先切到新会话， 让 pi 释放文件后再删除
		if (isActive && !(await newChat())) return;
		await window.pi.deleteSession(file);
		toast("会话已删除");
		await refreshSessions();
	} catch (err) {
		toast(`删除失败：${err.message}`, "error");
	}
}

els.recentsList.addEventListener("contextmenu", (e) => {
	const el = e.target.closest(".recent-item");
	if (!el) return;
	e.preventDefault();
	const path = el.dataset.path;
	if (!path) return;
	const active = el.classList.contains("active");
	openCtxMenu(e.clientX, e.clientY, [
		{ label: "在资源管理器中打开", action: () => window.pi.openPath(path).then((err) => err && toast(`打开失败：${err}`, "error")) },
		{ label: "复制项目路径", action: () => copyToClipboard(path) },
		{ sep: true },
		active
			? { label: "当前项目（不可移除）", disabled: true }
			: { label: "从项目列表移除", danger: true, action: () => removeProjectFromList(path) },
	]);
});

els.sessionsList.addEventListener("contextmenu", (e) => {
	const el = e.target.closest(".session-item");
	if (!el) return;
	e.preventDefault();
	const title = (el.querySelector(".title") || {}).textContent || "会话";
	if (el.classList.contains("current")) {
		openCtxMenu(e.clientX, e.clientY, [
			{ label: "重命名会话", action: () => renameCurrentSession(title) },
			{ sep: true },
			{ label: "当前会话尚未保存", disabled: true },
		]);
		return;
	}
	const file = el.dataset.file;
	if (!file) return;
	const isActive = el.classList.contains("active");
	openCtxMenu(e.clientX, e.clientY, [
		{
			label: isActive ? "重命名会话" : "重命名会话（仅当前会话）",
			disabled: !isActive,
			action: isActive ? () => renameCurrentSession(title) : undefined,
		},
		{ label: "打开会话文件夹", action: () => openContainingFolder(file) },
		{ label: "复制会话路径", action: () => copyToClipboard(file) },
		{ sep: true },
		{ label: "删除会话", danger: true, action: () => deleteSessionFile(file, title, isActive) },
	]);
});

document.addEventListener("click", (e) => {
	if (!els.ctxMenu.contains(e.target)) closeCtxMenu();
});
document.addEventListener("keydown", (e) => {
	if (e.key === "Escape") closeCtxMenu();
});
window.addEventListener("blur", closeCtxMenu);
document.querySelector(".sidebar-scroll").addEventListener("scroll", closeCtxMenu, { passive: true });
els.tvNodes.addEventListener("scroll", closeCtxMenu, { passive: true });

// ---------------------------------------------------------------------------
// 输入区
// ---------------------------------------------------------------------------

function autosizeInput() {
	els.input.style.height = "auto";
	els.input.style.height = Math.min(els.input.scrollHeight, 220) + "px";
}

async function sendCurrent() {
	const rawVal = els.input.value;
	const text = rawVal.trim();
	if (!text && S.attachments.length === 0) return;
	if (!S.cwd) {
		toast("请先选择项目文件夹", "warning");
		return;
	}
	if (!S.streaming && text.startsWith("!")) {
		const cmdText = text.slice(1).trim();
		if (!cmdText) {
			toast("请在 ! 后输入要执行的 Shell 命令", "warning");
			return;
		}
		if (S.attachments.length > 0) {
			toast("Shell 命令模式不支持携带图片附件，请先移除图片", "warning");
			return;
		}
		await runBashCommand(cmdText);
		return;
	}
	if (S.bashRunning) {
		toast("请等待当前 Shell 命令结束或先中止后再发送消息", "warning");
		return;
	}
	const message = text || "请看图片";
	const images = S.attachments.length
		? S.attachments.map((a) => ({ type: "image", data: a.data, mimeType: a.mime }))
		: undefined;
	try {
		if (S.streaming) {
			const mode = els.sendMode.value; // steer | followUp
			const cmd = { type: mode, message };
			if (images) cmd.images = images;
			await command(cmd);
		} else {
			const cmd = { type: "prompt", message };
			if (images) cmd.images = images;
			await command(cmd);
		}
		els.input.value = "";
		autosizeInput();
		hideCmdPopup();
		hideFilePopup();
		clearAttachments();
	} catch (err) {
		toast(`发送失败：${err.message}`, "error");
	}
}

els.btnSend.addEventListener("click", async () => {
	if (S.bashRunning) {
		await abortActiveBash();
		return;
	}
	if (S.streaming) {
		// 圆形按钮此时是停止键
		try {
			await command({ type: "abort" });
		} catch (err) {
			toast(`停止失败：${err.message}`, "error");
		}
		return;
	}
	sendCurrent();
});

// Ctrl+N 新建对话（顶栏按钮上有提示）
document.addEventListener("keydown", (e) => {
	if (!els.modalOverlay.hidden || !els.paletteOverlay.hidden) return;
	if (e.ctrlKey && !e.shiftKey && !e.altKey && e.key.toLowerCase() === "n") {
		e.preventDefault();
		els.btnNewChat.click();
	}
});

els.input.addEventListener("keydown", (e) => {
	const fileOpen = !els.filePopup.hidden;
	const cmdOpen = !els.cmdPopup.hidden;
	if (e.key === "Enter" && !e.shiftKey && !e.isComposing) {
		e.preventDefault();
		if (fileOpen) {
			applyMention();
			return;
		}
		if (cmdOpen && S.cmdHighlight >= 0) {
			applyCmdCompletion();
			return;
		}
		sendCurrent();
	} else if (e.key === "Tab") {
		if (fileOpen) {
			e.preventDefault();
			applyMention();
			return;
		}
		if (cmdOpen) {
			e.preventDefault();
			applyCmdCompletion();
		}
	} else if (e.key === "Escape") {
		if (fileOpen) {
			e.preventDefault();
			hideFilePopup();
			return;
		}
		if (cmdOpen) hideCmdPopup();
	} else if (fileOpen && (e.key === "ArrowDown" || e.key === "ArrowUp")) {
		e.preventDefault();
		moveFileHighlight(e.key === "ArrowDown" ? 1 : -1);
	} else if (cmdOpen && (e.key === "ArrowDown" || e.key === "ArrowUp")) {
		e.preventDefault();
		moveCmdHighlight(e.key === "ArrowDown" ? 1 : -1);
	}
});

els.input.addEventListener("input", () => {
	autosizeInput();
	updateBashModeHint();
	updateCmdPopup();
	updateMentionPopup();
});

// 斜杠命令补全
function updateCmdPopup() {
	const value = els.input.value;
	if (!value.startsWith("/") || value.includes(" ")) {
		hideCmdPopup();
		return;
	}
	const prefix = value.slice(1).toLowerCase();
	const matches = S.commandsCache.filter((c) => c.name.toLowerCase().startsWith(prefix)).slice(0, 12);
	if (matches.length === 0) {
		hideCmdPopup();
		return;
	}
	S.cmdHighlight = 0;
	els.cmdPopup.innerHTML = "";
	matches.forEach((c, i) => {
		const el = document.createElement("div");
		el.className = "cmd-item" + (i === 0 ? " highlight" : "");
		const name = document.createElement("span");
		name.className = "cmd-name";
		name.textContent = "/" + c.name;
		const desc = document.createElement("span");
		desc.className = "cmd-desc";
		desc.textContent = c.description || "";
		el.appendChild(name);
		el.appendChild(desc);
		el.onclick = () => {
			els.input.value = "/" + c.name + " ";
			autosizeInput();
			hideCmdPopup();
			els.input.focus();
		};
		els.cmdPopup.appendChild(el);
	});
	els.cmdPopup.hidden = false;
}

function hideCmdPopup() {
	els.cmdPopup.hidden = true;
	S.cmdHighlight = -1;
}

function moveCmdHighlight(delta) {
	const items = [...els.cmdPopup.querySelectorAll(".cmd-item")];
	if (!items.length) return;
	S.cmdHighlight = (S.cmdHighlight + delta + items.length) % items.length;
	items.forEach((el, i) => el.classList.toggle("highlight", i === S.cmdHighlight));
	if (items[S.cmdHighlight]) items[S.cmdHighlight].scrollIntoView({ block: "nearest" });
}

function applyCmdCompletion() {
	const items = els.cmdPopup.querySelectorAll(".cmd-item");
	if (S.cmdHighlight >= 0 && items[S.cmdHighlight]) {
		els.input.value = items[S.cmdHighlight].querySelector(".cmd-name").textContent + " ";
		autosizeInput();
		hideCmdPopup();
		els.input.focus();
	}
}

// ---------------------------------------------------------------------------
// @ 文件提及（项目内路径补全；pi RPC 不支持 @file 自动展开，模型会按需读取）
// ---------------------------------------------------------------------------

/** 光标前是否处于 @ 提及上下文：返回 { start, query }。 */
function mentionContext() {
	const el = els.input;
	const pos = el.selectionStart ?? el.value.length;
	const before = el.value.slice(0, pos);
	const m = /(^|\s)@([^\s@]*)$/.exec(before);
	if (!m) return null;
	return { start: pos - m[2].length - 1, query: m[2] };
}

function renderFilePopup(matches, hintText) {
	els.filePopup.innerHTML = "";
	if (hintText) {
		const hint = document.createElement("div");
		hint.className = "cmd-item hint";
		hint.textContent = hintText;
		els.filePopup.appendChild(hint);
		els.filePopup.hidden = false;
		return;
	}
	if (matches.length === 0) {
		const hint = document.createElement("div");
		hint.className = "cmd-item hint";
		hint.textContent = "无匹配文件";
		els.filePopup.appendChild(hint);
		els.filePopup.hidden = false;
		return;
	}
	matches.forEach((path, i) => {
		const el = document.createElement("div");
		el.className = "cmd-item" + (i === S.fileHighlight ? " highlight" : "");
		el.dataset.path = path;
		el.title = path;
		const name = document.createElement("span");
		name.className = "cmd-name";
		name.textContent = path.split("/").pop();
		el.appendChild(name);
		const dir = path.includes("/") ? path.slice(0, path.lastIndexOf("/")) : "";
		if (dir) {
			const desc = document.createElement("span");
			desc.className = "cmd-desc";
			desc.textContent = dir + "/";
			el.appendChild(desc);
		}
		el.onmousedown = (e) => e.preventDefault(); // 保持输入框焦点
		el.onclick = () => {
			S.fileHighlight = i;
			applyMention();
		};
		els.filePopup.appendChild(el);
	});
	els.filePopup.hidden = false;
}

function updateMentionPopup() {
	// 斜杠命令优先，二者不同时显示
	if (!els.cmdPopup.hidden) {
		hideFilePopup();
		return;
	}
	const ctx = mentionContext();
	if (!ctx) {
		hideFilePopup();
		return;
	}
	if (!filesCacheValid()) {
		loadProjectFiles(() => {
			if (mentionContext()) updateMentionPopup();
		});
		if (S.files === null || S.filesCwd !== S.cwd) {
			S.mentionCtx = ctx;
			S.fileMatches = [];
			renderFilePopup([], "正在扫描项目文件…");
			return;
		}
	}

	const q = ctx.query.toLowerCase();
	const rank = (f) => {
		const low = f.toLowerCase();
		const base = low.split("/").pop();
		if (low.startsWith(q)) return 0;
		if (base.startsWith(q)) return 1;
		if (base.includes(q)) return 2;
		return 3;
	};
	let matches = S.files.filter((f) => f.toLowerCase().includes(q));
	matches.sort((a, b) => rank(a) - rank(b) || a.length - b.length || a.localeCompare(b));
	matches = matches.slice(0, 40);

	S.mentionCtx = ctx;
	S.fileMatches = matches;
	S.fileHighlight = 0;
	renderFilePopup(matches);
}

function hideFilePopup() {
	els.filePopup.hidden = true;
	els.filePopup.innerHTML = "";
	S.fileMatches = [];
	S.mentionCtx = null;
	S.fileHighlight = 0;
}

function moveFileHighlight(delta) {
	const n = S.fileMatches.length;
	if (!n) return;
	S.fileHighlight = (S.fileHighlight + delta + n) % n;
	[...els.filePopup.querySelectorAll(".cmd-item")].forEach((el, i) => {
		el.classList.toggle("highlight", i === S.fileHighlight);
	});
	const cur = els.filePopup.children[S.fileHighlight];
	if (cur) cur.scrollIntoView({ block: "nearest" });
}

function applyMention() {
	const path = S.fileMatches[S.fileHighlight];
	const ctx = mentionContext();
	if (!path || !ctx) return;
	const el = els.input;
	const caret = el.selectionStart ?? el.value.length;
	const ref = /[\s"]/.test(path) ? `@"${path}"` : `@${path}`;
	const insert = ref + " ";
	el.value = el.value.slice(0, ctx.start) + insert + el.value.slice(caret);
	const pos = ctx.start + insert.length;
	el.setSelectionRange(pos, pos);
	autosizeInput();
	hideFilePopup();
	el.focus();
}

document.addEventListener("click", (e) => {
	if (!els.filePopup.hidden && !els.filePopup.contains(e.target) && e.target !== els.input) {
		hideFilePopup();
	}
});

// ---------------------------------------------------------------------------
// 顶栏交互
// ---------------------------------------------------------------------------

els.sessionName.addEventListener("input", syncTitleWidth);

els.sessionName.addEventListener("change", async () => {
	const name = els.sessionName.value.trim();
	if (!name) {
		toast("名称不能为空", "warning");
		updateTitleDisplay();
		return;
	}
	try {
		await command({ type: "set_session_name", name, timeoutMs: 10000 });
		S.explicitName = name;
		updateTitleDisplay();
		refreshSessions();
	} catch (err) {
		toast(`设置会话名失败：${err.message}`, "error");
		updateTitleDisplay();
	}
});

async function newChat() {
	if (!S.cwd) return false;
	if (S.streaming || S.bashRunning) {
		toast("请等待当前生成或 Shell 命令结束后再新建对话", "warning");
		return false;
	}
	try {
		const r = await command({ type: "new_session", timeoutMs: 10000 });
		if (r.data && r.data.cancelled) {
			toast("新建会话被扩展取消", "warning");
			return false;
		}
		clearChat();
		S.sessionFile = null;
		S.firstUserText = null;
		S.explicitName = "";
		updateTitleDisplay();
		appendNotice("新对话已开始");
		await rebuildFromState();
		els.input.focus();
		return true;
	} catch (err) {
		toast(`新建会话失败：${err.message}`, "error");
		return false;
	}
}

els.btnNewChat.addEventListener("click", newChat);

els.btnPickFolder.addEventListener("click", async () => {
	const folder = await window.pi.pickFolder();
	if (!folder) return;
	// 只有新目录才加入项目列表； 已在列表中的目录保持原顺序
	const recents = await window.pi.getRecents();
	if (!recents.some((r) => normPath(r.path) === normPath(folder))) {
		await window.pi.touchRecent(folder);
	}
	await startProject(folder);
});

// ---------------------------------------------------------------------------
// 会话事件订阅 + 启动
// ---------------------------------------------------------------------------

window.pi.onSessionEvent(({ kind, payload }) => {
	if (kind === "event") {
		handleEvent(payload);
	} else if (kind === "exit") {
		if (S.switchingSession) return;
		S.streaming = false;
		S.retrying = false;
		S.compacting = false;
		updateComposer();
		if (S.connect.status === "connecting") {
			// 探测期间退出： 自动重试一次； 仍失败才报错
			if (S.connect.retry < 1 && S.sessionMeta) {
				const seq = ++S.connect.seq;
				setConnectState("connecting", "pi 提前退出，正在重试…");
				setTimeout(() => {
					if (seq === S.connect.seq && S.sessionMeta) {
						startProject(S.sessionMeta.cwd, S.sessionMeta.sessionPath, { isRetry: true });
					}
				}, 600);
			} else {
				failConnect(
					`pi 进程已退出${payload.signal ? `（信号 ${payload.signal}）` : `（退出码 ${payload.code}）`}`,
					payload.stderrTail || ""
				);
			}
			return;
		}
		showBanner(
			`pi 进程已退出${payload.signal ? `（信号 ${payload.signal}）` : `（退出码 ${payload.code}）`}`,
			payload.stderrTail || ""
		);
		setUiSessionActive(false);
	} else if (kind === "spawn-error") {
		if (S.connect.status === "connecting") {
			failConnect(`pi 启动失败：${payload.message}`, "");
			return;
		}
		showBanner(`pi 启动失败：${payload.message}`, "");
		setUiSessionActive(false);
	} else if (kind === "files-changed") {
		// 宿主侧 watcher 已做 300ms 防抖，这里只需要在树可见时重扫。
		// 不在树视图时不重扫：既省一次目录遍历，也避免无谓的 git status 调用。
		S.filesChangedCount = (S.filesChangedCount || 0) + 1;
		if (!els.treeView.hidden) {
			S.filesRefreshCount = (S.filesRefreshCount || 0) + 1;
			refreshTree();
		}
	}
});

(async function boot() {
	marked.setOptions({ gfm: true, breaks: true });
	setConnectState("idle");
	const [recents, piPath, piPathConfigured, homeDir, appVersion, logPath] = await Promise.all([
		window.pi.getRecents(),
		window.pi.getPiPath(),
		window.pi.getPiPathConfig().catch(() => ""),
		window.pi.getHomeDir(),
		window.pi.getAppVersion().catch(() => ""),
		window.pi.getLogPath().catch(() => ""),
	]);
	S.piPath = piPath || "";
	S.piPathConfigured = piPathConfigured || "";
	S.homeDir = homeDir || "";
	S.appVersion = appVersion || "";
	S.piVersion = "";
	S.logPath = logPath || "";
	// 版本探测单独后台执行，不阻塞会话启动
	window.pi.getPiVersion()
		.then((v) => {
			S.piVersion = v || "";
			checkPiVersion();
			if (!els.settingsMenu.hidden) renderSettings();
		})
		.catch(() => {});
	await renderRecents();
	S.sessionsRoot = (await window.pi.getSessionsRoot()) || "";
	if (recents.length > 0) {
		await startProject(recents[0].path);
	} else {
		appendWelcome();
	}
	if (piPathMissing()) {
		toast("未找到 pi 可执行文件，请在左下角「设置 → pi → 选择…」指定路径", "warning", 8000);
	}
})();
