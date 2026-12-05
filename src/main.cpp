// main.cpp - WinBatHP entry point.
//
// Design goals:
//   * Least privilege: runs as the normal user, never elevated, no network.
//   * Near-zero idle cost: the process sleeps in GetMessage() and only wakes
//     for power events, an occasional coalescable timer, or user clicks.
//   * Windows 10 and 11, x64 and ARM64.

#include <windows.h>
#include <shellapi.h>
#include <windowsx.h>

#include <string>

#include "battery.h"
#include "flyout.h"
#include "format.h"
#include "settings.h"
#include "tray_icon.h"

namespace {

constexpr wchar_t kMainClass[] = L"WinBatHP.Main";
// Per-session name. Includes a GUID so it won't collide with other apps.
constexpr wchar_t kSingleInstanceMutex[] = L"Local\\WinBatHP-7f3c2a9e-5d41-4b8e-9a6f-2c1e8d0b4f73";

constexpr UINT WM_TRAYICON = WM_APP + 1;
constexpr UINT_PTR kRefreshTimerId = 1;

// Battery health changes slowly (full-charge capacity is re-learned by the
// firmware over charge cycles), and AC/DC changes and resume-from-sleep
// already trigger a refresh. So the periodic refresh is a rare safety net.
// These are tunable design choices, not measured values.
constexpr UINT kRefreshIntervalMs = 60 * 60 * 1000;  // 1 hour
constexpr ULONG kRefreshToleranceMs = 10 * 60 * 1000;  // let Windows batch the wake-up

// GUID_ACDC_POWER_SOURCE {5D3E9A59-E9D5-4B00-A6BD-FF34FF516548}. Defined
// locally so the build doesn't depend on initguid.h or an import library.
constexpr GUID kAcDcPowerSource = {
    0x5d3e9a59, 0xe9d5, 0x4b00, {0xa6, 0xbd, 0xff, 0x34, 0xff, 0x51, 0x65, 0x48}};

enum MenuId : UINT { IDM_REFRESH = 100, IDM_AUTOSTART, IDM_EXIT };

struct App {
    HINSTANCE instance = nullptr;
    HWND hwnd = nullptr;
    UINT taskbarCreatedMsg = 0;
    HPOWERNOTIFY acdcNotify = nullptr;

    TrayIcon tray;
    Flyout flyout;
    BatterySnapshot snapshot;

    HICON icon = nullptr;
    std::wstring iconText;
    std::wstring tooltip;
    int iconSize = 0;
    bool iconLight = false;
};

App g_app;

// ---------------------------------------------------------------------------
// Process hardening and efficiency
// ---------------------------------------------------------------------------

void HardenProcess() {
    // Only load DLLs from System32 (blocks DLL planting next to the exe or in
    // the current directory).
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);

    // Terminate instead of continuing after heap corruption.
    HeapSetInformation(nullptr, HeapEnableTerminationOnCorruption, nullptr, 0);

    // Refuse to load images from network shares or low-integrity locations,
    // and prefer System32 copies of DLLs.
    PROCESS_MITIGATION_IMAGE_LOAD_POLICY imageLoad{};
    imageLoad.NoRemoteImages = 1;
    imageLoad.NoLowMandatoryLabelImages = 1;
    imageLoad.PreferSystem32Images = 1;
    SetProcessMitigationPolicy(ProcessImageLoadPolicy, &imageLoad, sizeof(imageLoad));
}

void EnableEfficiencyMode() {
    // EcoQoS on Windows 11 (power throttling on Windows 10 1709+): tells the
    // scheduler this process never needs high performance.
    PROCESS_POWER_THROTTLING_STATE state{};
    state.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    state.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED | PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;
    state.StateMask = state.ControlMask;
    if (!SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &state, sizeof(state))) {
        // IGNORE_TIMER_RESOLUTION is Windows 11 only; retry without it on Windows 10.
        state.ControlMask = state.StateMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
        SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &state, sizeof(state));
    }
}

// ---------------------------------------------------------------------------
// Tray icon
// ---------------------------------------------------------------------------

void BuildIconTextAndTooltip(const BatterySnapshot& s, std::wstring& text, std::wstring& tip) {
    if (s.batteries.empty()) {
        text = L"--";
        tip = L"WinBatHP\nNo battery detected";
    } else if (!s.combinedValid) {
        text = L"--";
        tip = L"WinBatHP\nBattery health unavailable: this battery doesn't report its capacity";
    } else {
        text = std::to_wstring(RoundPercent(s.combinedHealthPercent));
        tip = L"WinBatHP\nBattery health: " + FormatPercent1(s.combinedHealthPercent) + L"\n" +
              FormatThousands(s.totalFullCharge) + L" of " + FormatThousands(s.totalDesign) + L" mWh";
    }
}

int CurrentIconSize() {
    const UINT dpi = g_app.hwnd ? GetDpiForWindow(g_app.hwnd) : 96;
    return GetSystemMetricsForDpi(SM_CXSMICON, dpi ? dpi : 96);
}

// Re-reads the battery and updates the tray. Regenerates the icon bitmap
// only when something visible actually changed.
void Refresh(bool forceIcon = false) {
    g_app.snapshot = ReadBatteries();

    std::wstring text, tip;
    BuildIconTextAndTooltip(g_app.snapshot, text, tip);
    const int size = CurrentIconSize();
    const bool light = SystemUsesLightTheme();

    const bool iconChanged = forceIcon || !g_app.icon || text != g_app.iconText ||
                             size != g_app.iconSize || light != g_app.iconLight;
    if (!iconChanged && tip == g_app.tooltip) return;

    if (iconChanged) {
        HICON fresh = CreateNumberIcon(text, size, light);
        if (!fresh) return;
        if (g_app.icon) DestroyIcon(g_app.icon);
        g_app.icon = fresh;
        g_app.iconText = text;
        g_app.iconSize = size;
        g_app.iconLight = light;
    }
    g_app.tooltip = tip;
    g_app.tray.Update(g_app.icon, g_app.tooltip);
}

void AddTrayIcon() {
    Refresh(true);
    g_app.tray.Add(g_app.hwnd, WM_TRAYICON, g_app.icon, g_app.tooltip);
}

// ---------------------------------------------------------------------------
// Flyout and menu
// ---------------------------------------------------------------------------

void ToggleFlyout() {
    if (g_app.flyout.IsOpen()) {
        g_app.flyout.Close();
        return;
    }
    // A click on the icon while the flyout is open first deactivates (and
    // closes) the flyout; don't immediately reopen it on that same click.
    if (GetTickCount64() - g_app.flyout.LastDeactivatedTick() < GetDoubleClickTime()) return;

    Refresh();  // show live numbers

    RECT anchor{};
    if (!g_app.tray.GetRect(anchor)) {
        POINT pt;
        GetCursorPos(&pt);
        anchor = {pt.x, pt.y, pt.x + 1, pt.y + 1};
    }
    g_app.flyout.Show(g_app.instance, anchor, g_app.snapshot);
}

void ShowContextMenu(int x, int y) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, IDM_REFRESH, L"Refresh now");
    AppendMenuW(menu, MF_STRING | (IsAutostartEnabled() ? MF_CHECKED : 0), IDM_AUTOSTART, L"Start with Windows");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_EXIT, L"Exit");

    // Required so the menu closes when the user clicks elsewhere.
    SetForegroundWindow(g_app.hwnd);
    const UINT flags = TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY |
                       (GetSystemMetrics(SM_MENUDROPALIGNMENT) ? TPM_RIGHTALIGN : TPM_LEFTALIGN);
    const UINT cmd = TrackPopupMenuEx(menu, flags, x, y, g_app.hwnd, nullptr);
    PostMessageW(g_app.hwnd, WM_NULL, 0, 0);
    DestroyMenu(menu);

    switch (cmd) {
        case IDM_REFRESH: Refresh(true); break;
        case IDM_AUTOSTART: SetAutostartEnabled(!IsAutostartEnabled()); break;
        case IDM_EXIT: DestroyWindow(g_app.hwnd); break;
        default: break;
    }
}

// ---------------------------------------------------------------------------
// Main (hidden) window
// ---------------------------------------------------------------------------

LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (g_app.taskbarCreatedMsg != 0 && msg == g_app.taskbarCreatedMsg) {
        // Explorer restarted: the old icon is gone, add it again.
        AddTrayIcon();
        return 0;
    }

    switch (msg) {
        case WM_TRAYICON:
            switch (LOWORD(lParam)) {
                case NIN_SELECT:
                case NIN_KEYSELECT:
                    ToggleFlyout();
                    break;
                case WM_CONTEXTMENU:
                    g_app.flyout.Close();
                    ShowContextMenu(GET_X_LPARAM(wParam), GET_Y_LPARAM(wParam));
                    break;
            }
            return 0;

        case WM_POWERBROADCAST:
            if (wParam == PBT_POWERSETTINGCHANGE || wParam == PBT_APMRESUMEAUTOMATIC) Refresh();
            return TRUE;

        case WM_TIMER:
            if (wParam == kRefreshTimerId) Refresh();
            return 0;

        case WM_SETTINGCHANGE:
            // Taskbar switched between light and dark: redraw the number.
            if (lParam && lstrcmpiW(reinterpret_cast<const wchar_t*>(lParam), L"ImmersiveColorSet") == 0) {
                Refresh(true);
            }
            return 0;

        case WM_DISPLAYCHANGE:
        case WM_DPICHANGED:
            Refresh(true);  // icon size may have changed
            return 0;

        case WM_ENDSESSION:
            // Signing out, shutting down, or the installer's Restart Manager
            // asking us to exit so files can be replaced.
            if (wParam) DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY:
            g_app.flyout.Close();
            g_app.tray.Remove();
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    HardenProcess();
    EnableEfficiencyMode();

    // One instance per user session.
    HANDLE mutex = CreateMutexW(nullptr, FALSE, kSingleInstanceMutex);
    if (!mutex || GetLastError() == ERROR_ALREADY_EXISTS) {
        if (mutex) CloseHandle(mutex);
        return 0;
    }

    g_app.instance = instance;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = MainWndProc;
    wc.hInstance = instance;
    wc.lpszClassName = kMainClass;
    if (!RegisterClassExW(&wc) || !Flyout::RegisterWindowClass(instance)) return 1;

    // A hidden top-level window (not HWND_MESSAGE): message-only windows
    // don't receive the "TaskbarCreated" broadcast or WM_SETTINGCHANGE.
    g_app.hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, kMainClass, L"WinBatHP", WS_POPUP,
                                 0, 0, 0, 0, nullptr, nullptr, instance, nullptr);
    if (!g_app.hwnd) return 1;

    g_app.taskbarCreatedMsg = RegisterWindowMessageW(L"TaskbarCreated");

    // Wake only when the power source changes (plugged / unplugged).
    g_app.acdcNotify = RegisterPowerSettingNotification(g_app.hwnd, &kAcDcPowerSource, DEVICE_NOTIFY_WINDOW_HANDLE);

    AddTrayIcon();
    SetCoalescableTimer(g_app.hwnd, kRefreshTimerId, kRefreshIntervalMs, nullptr, kRefreshToleranceMs);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (g_app.acdcNotify) UnregisterPowerSettingNotification(g_app.acdcNotify);
    if (g_app.icon) DestroyIcon(g_app.icon);
    CloseHandle(mutex);
    return static_cast<int>(msg.wParam);
}
