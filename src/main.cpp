// main.cpp — Win32 宿主： frameless 窗口 + WebView2 + 消息循环
#include "bridge.h"
#include "util.h"

#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <shellscalingapi.h>
#include <wrl.h>
#include <WebView2.h>
#include <exception>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Callback;

namespace {

AppState g_app;
ComPtr<ICoreWebView2Controller> g_controller;
ComPtr<ICoreWebView2Environment> g_environment;

constexpr int kResizeBorder = 6; // frameless 缩放手势热区（ WebView 内缩留白）
constexpr wchar_t kWindowClass[] = L"PiDesktopHostWindow";
constexpr wchar_t kVirtualHost[] = L"pi-desktop.local";

std::wstring WebRoot() {
	std::wstring exeWeb = ExeDir() + L"\\web";
	if (DirExists(exeWeb)) return exeWeb;
	return ExeDir() + L"\\..\\web";
}

void UpdateWebViewBounds(HWND hwnd) {
	if (!g_controller) return;
	RECT rc;
	GetClientRect(hwnd, &rc);
	int inset = IsZoomed(hwnd) ? 0 : kResizeBorder;
	RECT bounds{ rc.left + inset, rc.top + inset, rc.right - inset, rc.bottom - inset };
	g_controller->put_Bounds(bounds);
}

// http(s) 之外的协议一律不在应用内打开；http(s) 交给系统默认浏览器
bool IsExternalHttpUrl(const std::wstring& u) {
	if (u.size() < 8 || u.find_first_of(L"\r\n\t") != std::wstring::npos) return false;
	std::wstring lower = ToLowerW(u);
	return lower.rfind(L"https://", 0) == 0 || lower.rfind(L"http://", 0) == 0;
}

void WireWebViewEvents() {
	// 来自 JS 的 invoke
	g_app.webview->add_WebMessageReceived(
		Callback<ICoreWebView2WebMessageReceivedEventHandler>(
			[](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
				// WRL 的 DelegateInvokeHelper::Invoke 声明为 throw()：
				// 任何逃出去的异常都会变成 std::terminate（进程直接消失）。
				// 所以整个回调整体兜住，不只是 BridgeHandleMessage 那一段。
				try {
					// 只接受虚拟主机页面的消息，防止被导航到外部页面后伪造 IPC
					LPWSTR source = nullptr;
					if (FAILED(args->get_Source(&source)) || !source) {
						LogLine("webmessage rejected: source unavailable");
						return S_OK;
					}
					std::wstring src(source);
					CoTaskMemFree(source);
					if (src.rfind(L"https://pi-desktop.local/", 0) != 0) {
						LogLine("webmessage rejected: untrusted source");
						return S_OK;
					}
					LPWSTR raw = nullptr;
					if (SUCCEEDED(args->TryGetWebMessageAsString(&raw)) && raw) {
						try {
							BridgeHandleMessage(g_app, WideToUtf8(raw));
						} catch (const std::exception& e) {
							LogLine(std::string("webmessage fatal: ") + e.what());
						} catch (...) {
							LogLine("webmessage fatal: unknown exception");
						}
						CoTaskMemFree(raw);
					}
				} catch (const std::exception& e) {
					LogLine(std::string("webmessage callback exception: ") + e.what());
				} catch (...) {
					LogLine("webmessage callback unknown exception");
				}
				return S_OK;
			}).Get(), nullptr);

	// 顶层导航只允许应用自身页面：模型输出里的链接等一律取消，http(s) 交给系统默认浏览器，
	// 避免点击链接后整个界面被外部网页替换（应用内没有返回入口）
	g_app.webview->add_NavigationStarting(
		Callback<ICoreWebView2NavigationStartingEventHandler>(
			[](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
				LPWSTR uri = nullptr;
				if (SUCCEEDED(args->get_Uri(&uri)) && uri) {
					std::wstring u(uri);
					CoTaskMemFree(uri);
					if (u.rfind(L"https://pi-desktop.local/", 0) != 0) {
						args->put_Cancel(TRUE);
						if (IsExternalHttpUrl(u)) {
							LogLine("navigation blocked, open externally: " + WideToUtf8(u));
							ShellOpen(u);
						} else {
							LogLine("navigation blocked: " + WideToUtf8(u));
						}
					}
				}
				return S_OK;
			}).Get(), nullptr);

	// 中键/Ctrl+点击/target=_blank 的新窗口请求：不开应用内新 WebView，http(s) 交给系统默认浏览器
	g_app.webview->add_NewWindowRequested(
		Callback<ICoreWebView2NewWindowRequestedEventHandler>(
			[](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT {
				args->put_Handled(TRUE);
				LPWSTR uri = nullptr;
				if (SUCCEEDED(args->get_Uri(&uri)) && uri) {
					std::wstring u(uri);
					CoTaskMemFree(uri);
					if (IsExternalHttpUrl(u)) ShellOpen(u);
				}
				return S_OK;
			}).Get(), nullptr);

	// 页面加载完成后： 启用非客户区支持（ -webkit-app-region: drag 生效）
	g_app.webview->add_NavigationCompleted(
		Callback<ICoreWebView2NavigationCompletedEventHandler>(
			[](ICoreWebView2* sender, ICoreWebView2NavigationCompletedEventArgs* args) -> HRESULT {
				BOOL success = FALSE;
				if (args) args->get_IsSuccess(&success);
				LogLine("navigation completed success=" + std::to_string(success));
				ICoreWebView2Settings* rawSettings = nullptr;
				if (SUCCEEDED(sender->get_Settings(&rawSettings)) && rawSettings) {
					ICoreWebView2Settings9* s9 = nullptr;
					if (SUCCEEDED(rawSettings->QueryInterface(IID_PPV_ARGS(&s9))) && s9) {
						s9->put_IsNonClientRegionSupportEnabled(TRUE);
						s9->Release();
					}
					rawSettings->Release();
				}
				return S_OK;
			}).Get(), nullptr);
}

HRESULT InitializeWebView(HWND hwnd) {
	std::wstring userData = AppDataLocal() + L"\\pi Desktop\\WebView2";
	EnsureDir(userData);
	auto showWebViewFatal = [hwnd](HRESULT hr) {
		LogLine("webview init failed hr=0x" + std::to_string((unsigned)hr));
		MessageBoxW(hwnd,
			L"WebView2 初始化失败。\n请确认已安装 Microsoft Edge WebView2 Runtime。",
			L"pi Desktop", MB_ICONERROR | MB_OK);
		DestroyWindow(hwnd);
	};
	auto handler = Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
		[hwnd, showWebViewFatal](HRESULT result, ICoreWebView2Environment* env) -> HRESULT {
			LogLine("env completed hr=0x" + std::to_string((unsigned)result));
			if (FAILED(result) || !env) {
				showWebViewFatal(result);
				return result;
			}
			g_environment = env;
			auto controllerHandler = Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
				[hwnd, showWebViewFatal](HRESULT result2, ICoreWebView2Controller* controller) -> HRESULT {
					LogLine("controller completed hr=0x" + std::to_string((unsigned)result2));
					if (FAILED(result2) || !controller) {
						showWebViewFatal(result2);
						return result2;
					}
					g_controller = controller;
					controller->get_CoreWebView2(&g_app.webview);
					UpdateWebViewBounds(hwnd);
					WireWebViewEvents();

					// 背景色（ 与应用白底一致， 避免加载闪烁）
					ICoreWebView2Controller2* c2 = nullptr;
					if (SUCCEEDED(controller->QueryInterface(IID_PPV_ARGS(&c2))) && c2) {
						COREWEBVIEW2_COLOR bg{ 255, 255, 255, 255 }; // A R G B
						c2->put_DefaultBackgroundColor(bg);
						c2->Release();
					}

					// 虚拟主机映射（ 静态资源走 https 源， CSP 'self' 正常工作）
					ComPtr<ICoreWebView2_3> webview3;
					if (SUCCEEDED(g_app.webview.As(&webview3))) {
						webview3->SetVirtualHostNameToFolderMapping(
							kVirtualHost, WebRoot().c_str(), COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_DENY_CORS);
					}
					g_app.webview->Navigate((std::wstring(L"https://") + kVirtualHost + L"/index.html").c_str());
					return S_OK;
				});
			return env->CreateCoreWebView2Controller(hwnd, controllerHandler.Get());
		});
	return CreateCoreWebView2EnvironmentWithOptions(nullptr, userData.c_str(), nullptr, handler.Get());
}

void HandleHitTest(LRESULT* result, HWND hwnd, LPARAM lParam) {
	if (IsZoomed(hwnd)) {
		*result = HTCLIENT;
		return;
	}
	POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
	ScreenToClient(hwnd, &pt);
	RECT rc;
	GetClientRect(hwnd, &rc);
	bool left = pt.x < kResizeBorder;
	bool right = pt.x >= rc.right - kResizeBorder;
	bool top = pt.y < kResizeBorder;
	bool bottom = pt.y >= rc.bottom - kResizeBorder;
	LRESULT hit = HTCLIENT;
	if (top && left) hit = HTTOPLEFT;
	else if (top && right) hit = HTTOPRIGHT;
	else if (bottom && left) hit = HTBOTTOMLEFT;
	else if (bottom && right) hit = HTBOTTOMRIGHT;
	else if (left) hit = HTLEFT;
	else if (right) hit = HTRIGHT;
	else if (top) hit = HTTOP;
	else if (bottom) hit = HTBOTTOM;
	*result = hit;
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
	switch (msg) {
	case WM_NCCALCSIZE:
		if (wParam == TRUE) return 0; // 去掉原生非客户区（ frameless）
		break;

	case WM_NCACTIVATE:
		return TRUE;

	case WM_NCHITTEST: {
		LRESULT result = HTCLIENT;
		HandleHitTest(&result, hwnd, lParam);
		return result;
	}

	case WM_GETMINMAXINFO: {
		auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
		mmi->ptMinTrackSize.x = 900;
		mmi->ptMinTrackSize.y = 600;
		// 无原生边框（ WM_NCCALCSIZE 返回 0）时，系统默认把最大化铺满整个显示器并盖住任务栏：
		// 这里按窗口所在显示器的工作区给出最大化矩形
		MONITORINFO mi{};
		mi.cbSize = sizeof(mi);
		if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi)) {
			mmi->ptMaxPosition.x = mi.rcWork.left - mi.rcMonitor.left;
			mmi->ptMaxPosition.y = mi.rcWork.top - mi.rcMonitor.top;
			mmi->ptMaxSize.x = mi.rcWork.right - mi.rcWork.left;
			mmi->ptMaxSize.y = mi.rcWork.bottom - mi.rcWork.top;
		}
		return 0;
	}

	case WM_SIZE:
		UpdateWebViewBounds(hwnd);
		return 0;

	case WM_DPICHANGED: {
		RECT* suggested = reinterpret_cast<RECT*>(lParam);
		SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
			suggested->right - suggested->left, suggested->bottom - suggested->top,
			SWP_NOZORDER | SWP_NOACTIVATE);
		return 0;
	}

	case WM_APP_PI_EVENT: {
		std::unique_ptr<std::string> raw(reinterpret_cast<std::string*>(lParam));
		std::string channel = "{\"channel\":\"pi-session-event\",\"data\":" + *raw + "}";
		if (g_app.webview) {
			HRESULT hr = g_app.webview->PostWebMessageAsJson(Utf8ToWide(channel).c_str());
			if (FAILED(hr)) LogLine("PostWebMessageAsJson failed hr=0x" + std::to_string((unsigned)hr));
		} else {
			LogLine("WM_APP_PI_EVENT dropped: webview is null");
		}
		return 0;
	}

	case WM_APP_BRIDGE_REPLY: {
		std::unique_ptr<std::string> raw(reinterpret_cast<std::string*>(lParam));
		if (g_app.webview) g_app.webview->PostWebMessageAsJson(Utf8ToWide(*raw).c_str());
		return 0;
	}

	case WM_CLOSE:
		LogLine("WM_CLOSE");
		{
			WINDOWPLACEMENT wp{};
			wp.length = sizeof(wp);
			if (GetWindowPlacement(hwnd, &wp)) {
				RECT nr = wp.rcNormalPosition;
				int w = nr.right - nr.left;
				int h = nr.bottom - nr.top;
				// 只在尺寸合理时保存：窗口被最小化 / 异常压缩时 rcNormalPosition 可能退化，
				// 坏尺寸一旦写进配置，下次启动就恢复成无法操作的窄窗口（实测出现过 150x18）。
				if (w >= 900 && h >= 600) {
					g_app.recents.SetWindowState(nr.left, nr.top, w, h, wp.showCmd == SW_SHOWMAXIMIZED);
				} else {
					LogLine("window state not saved: degenerate size " + std::to_string(w) + "x" + std::to_string(h));
				}
			}
		}
		g_app.StopLifecycleWorker(); // 先停止生命周期工作线程（避免它正在 start 新会话或重启监听）
		g_app.session.stop();
		g_app.StopSessionsWorker(); // 等会话列表扫描线程收尾（避免退出时销毁仍在运行的线程）
		g_app.StopGitWorker();      // 同上：git 任务线程
		g_app.watcher.stop();       // 目录监听线程 + 目录句柄
		DestroyWindow(hwnd);
		return 0;

	case WM_DESTROY:
		LogLine("WM_DESTROY");
		// 官方要求退出前显式 Close()：只 Release 的话，部分 WebView2 版本
		// 会在进程退出时崩在运行时内部（用户看到的是"关窗时闪一下崩溃"）。
		if (g_controller) {
			g_controller->Close();
			g_controller = nullptr;
		}
		g_app.webview = nullptr;
		g_environment = nullptr;
		PostQuitMessage(0);
		return 0;

	default:
		break;
	}
	return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int nCmdShow) {
	LogLine("=== app start ===");
	SetUnhandledExceptionFilter([](EXCEPTION_POINTERS* info) -> LONG {
		if (info && info->ExceptionRecord) {
			LogLine("UNHANDLED EXCEPTION code=0x" + std::to_string((unsigned)info->ExceptionRecord->ExceptionCode));
		}
		return EXCEPTION_EXECUTE_HANDLER;
	});
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

	// 单实例保护：已有实例时激活其窗口并退出，避免两个进程共写配置/会话
	HANDLE instanceMutex = CreateMutexW(nullptr, TRUE, L"Local\\pi-desktop-single-instance");
	const bool alreadyRunning = instanceMutex && GetLastError() == ERROR_ALREADY_EXISTS;
	if (alreadyRunning) {
		HWND existing = nullptr;
		for (int i = 0; i < 50 && !existing; i++) { // 等第一个实例把窗口建出来（最多 5 秒）
			existing = FindWindowW(kWindowClass, nullptr);
			if (!existing) Sleep(100);
		}
		if (existing) {
			if (IsIconic(existing)) ShowWindow(existing, SW_RESTORE);
			else ShowWindow(existing, SW_SHOW);
			BringWindowToTop(existing);
			if (!SetForegroundWindow(existing)) SwitchToThisWindow(existing, TRUE);
			LogLine("second instance: activated existing window");
		} else {
			LogLine("second instance: existing window not found");
		}
		CloseHandle(instanceMutex);
		return 0;
	}

	CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
	LogLine("com initialized");

	WNDCLASSEXW wc{};
	wc.cbSize = sizeof(wc);
	wc.style = CS_HREDRAW | CS_VREDRAW;
	wc.lpfnWndProc = WndProc;
	wc.hInstance = hInstance;
	wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
	wc.hbrBackground = CreateSolidBrush(RGB(255, 255, 255));
	wc.lpszClassName = kWindowClass;
	wc.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(1));
	wc.hIconSm = wc.hIcon;
	RegisterClassExW(&wc);

	HWND hwnd = CreateWindowExW(WS_EX_APPWINDOW, kWindowClass, L"pi Desktop",
		WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU,
		CW_USEDEFAULT, CW_USEDEFAULT, 1280, 860, nullptr, nullptr, hInstance, nullptr);
	if (!hwnd) return 1;

	g_app.hwnd = hwnd;
	LogLine("window created");

	// 恢复上次窗口位置/尺寸（ 校验仍在可见显示器工作区内）
	int wx = 0, wy = 0, ww = 0, wh = 0;
	bool wmax = false;
	if (g_app.recents.GetWindowState(wx, wy, ww, wh, wmax)) {
		if (ww < 900) ww = 900;
		if (wh < 600) wh = 600;
		RECT r{ wx, wy, wx + ww, wy + wh };
		HMONITOR mon = MonitorFromRect(&r, MONITOR_DEFAULTTONULL);
		if (mon) {
			MONITORINFO mi{};
			mi.cbSize = sizeof(mi);
			if (GetMonitorInfoW(mon, &mi)) {
				const RECT& work = mi.rcWork;
				if (ww > work.right - work.left) ww = work.right - work.left;
				if (wh > work.bottom - work.top) wh = work.bottom - work.top;
				if (wx < work.left) wx = work.left;
				if (wy < work.top) wy = work.top;
				if (wx + ww > work.right) wx = work.right - ww;
				if (wy + wh > work.bottom) wy = work.bottom - wh;
				SetWindowPos(hwnd, nullptr, wx, wy, ww, wh, SWP_NOZORDER | SWP_NOACTIVATE);
			}
		}
	}

	// DWM 圆角（ Win11）+ 阴影
	DWM_WINDOW_CORNER_PREFERENCE corner = DWMWCP_ROUND;
	DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
	MARGINS margins{ 0, 0, 1, 0 }; // 1px 底部阴影触发
	DwmExtendFrameIntoClientArea(hwnd, &margins);

	ShowWindow(hwnd, wmax ? SW_SHOWMAXIMIZED : (nCmdShow == 0 ? SW_SHOWDEFAULT : nCmdShow));
	UpdateWindow(hwnd);

	HRESULT hr = InitializeWebView(hwnd);
	LogLine("InitializeWebView hr=0x" + std::to_string((unsigned)hr));
	if (FAILED(hr)) {
		MessageBoxW(hwnd,
			L"WebView2 初始化失败。\n请确认已安装 Microsoft Edge WebView2 Runtime。",
			L"pi Desktop", MB_ICONERROR | MB_OK);
		// 提前 return 也要配对清理，否则 COM 未反初始化、单实例互斥句柄泄漏
		DestroyWindow(hwnd);
		CoUninitialize();
		if (instanceMutex) CloseHandle(instanceMutex);
		return 1;
	}

	MSG msg;
	while (GetMessageW(&msg, nullptr, 0, 0)) {
		TranslateMessage(&msg);
		DispatchMessageW(&msg);
	}

	LogLine("message loop ended");
	g_app.session.stop();
	CoUninitialize();
	if (instanceMutex) CloseHandle(instanceMutex);
	return 0;
}