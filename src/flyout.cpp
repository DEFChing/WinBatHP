#include "flyout.h"

#include <dwmapi.h>

#include <algorithm>
#include <string>
#include <vector>

#include "format.h"
#include "settings.h"

namespace {

constexpr wchar_t kFlyoutClass[] = L"WinBatHP.Flyout";

// DWM attributes; defined here because older SDK headers lack them.
// Calls simply fail on Windows versions that don't support them.
constexpr DWORD kDwmUseImmersiveDarkMode = 20;     // DWMWA_USE_IMMERSIVE_DARK_MODE
constexpr DWORD kDwmWindowCornerPreference = 33;   // DWMWA_WINDOW_CORNER_PREFERENCE (Win11)
constexpr int kDwmCornerRound = 2;                 // DWMWCP_ROUND

// Layout, in device-independent pixels (scaled by the monitor DPI).
constexpr int kWidth = 340;
constexpr int kPad = 20;
constexpr int kTitleRow = 20;
constexpr int kBigRow = 48;
constexpr int kCaptionRow = 18;
constexpr int kBarHeight = 6;
constexpr int kSubheaderRow = 22;
constexpr int kRow = 24;
constexpr int kSectionGap = 12;
constexpr int kEdgeMargin = 12;  // gap between flyout and taskbar

struct Row {
    std::wstring label;
    std::wstring value;
};

struct Palette {
    COLORREF background, text, secondary, track, border, accent;
};

Palette MakePalette(bool light) {
    COLORREF accent = RGB(0, 120, 215);  // Windows default blue as a fallback
    DWORD argb = 0;
    BOOL opaque = FALSE;
    if (SUCCEEDED(DwmGetColorizationColor(&argb, &opaque))) {
        accent = RGB((argb >> 16) & 0xFF, (argb >> 8) & 0xFF, argb & 0xFF);
    }
    if (light) {
        return {RGB(243, 243, 243), RGB(0, 0, 0), RGB(96, 96, 96), RGB(218, 218, 218), RGB(200, 200, 200), accent};
    }
    return {RGB(32, 32, 32), RGB(255, 255, 255), RGB(170, 170, 170), RGB(64, 64, 64), RGB(70, 70, 70), accent};
}

std::wstring CapacityText(unsigned long mwh) {
    return mwh ? FormatThousands(mwh) + L" mWh" : L"Not reported";
}

std::vector<Row> BuildRows(const BatteryReading& b, bool includeHealth) {
    std::vector<Row> rows;
    if (includeHealth) {
        rows.push_back({L"Health", b.healthValid ? FormatPercent1(b.healthPercent) : L"Unavailable"});
    }
    rows.push_back({L"Full-charge capacity", CapacityText(b.fullChargeCapacity)});
    rows.push_back({L"Design capacity", CapacityText(b.designCapacity)});
    if (b.healthValid) {
        rows.push_back({L"Capacity lost",
                        b.healthPercent < 100.0 ? FormatPercent1(100.0 - b.healthPercent)
                                                : L"None (above design)"});
    }
    rows.push_back({L"Cycle count", b.cycleCount ? FormatThousands(b.cycleCount) : L"Not reported"});

    std::wstring state = b.charging ? L"Charging" : b.onAc ? L"Plugged in" : L"On battery";
    rows.push_back({L"Current charge",
                    b.chargeValid ? FormatPercent1(b.chargePercent) + L" · " + state : state});

    if (!b.chemistry.empty()) rows.push_back({L"Chemistry", b.chemistry});
    if (!b.manufacturer.empty()) rows.push_back({L"Manufacturer", b.manufacturer});
    if (!b.deviceName.empty()) rows.push_back({L"Model", b.deviceName});
    return rows;
}

void FillSolid(HDC dc, const RECT& rc, COLORREF color) {
    SetDCBrushColor(dc, color);
    FillRect(dc, &rc, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}

void FillRounded(HDC dc, const RECT& rc, int radius, COLORREF color) {
    SetDCBrushColor(dc, color);
    HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(DC_BRUSH));
    HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
    // RoundRect excludes the right/bottom edge when using a null pen, hence +1.
    RoundRect(dc, rc.left, rc.top, rc.right + 1, rc.bottom + 1, radius, radius);
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
}

void DrawTextIn(HDC dc, HFONT font, COLORREF color, const std::wstring& text, RECT rc, UINT flags) {
    HGDIOBJ old = SelectObject(dc, font);
    SetTextColor(dc, color);
    DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &rc,
              flags | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    SelectObject(dc, old);
}

HFONT MakeFont(int pixelHeight, int weight) {
    return CreateFontW(-pixelHeight, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
}

// Places a w*h window next to `anchor`, on whichever edge the taskbar is
// (Windows 11 now allows any edge), clamped inside the monitor's work area.
POINT PlaceNear(const RECT& anchor, int w, int h, int margin) {
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(MonitorFromRect(&anchor, MONITOR_DEFAULTTONEAREST), &mi);
    const RECT& work = mi.rcWork;
    const RECT& full = mi.rcMonitor;

    const int cx = (anchor.left + anchor.right) / 2;
    const int cy = (anchor.top + anchor.bottom) / 2;

    enum class Edge { Bottom, Top, Left, Right } edge;
    if (work.bottom < full.bottom) edge = Edge::Bottom;
    else if (work.top > full.top) edge = Edge::Top;
    else if (work.left > full.left) edge = Edge::Left;
    else if (work.right < full.right) edge = Edge::Right;
    else {  // auto-hide taskbar: infer from where the icon is
        const int dxL = cx - full.left, dxR = full.right - cx, dyT = cy - full.top, dyB = full.bottom - cy;
        const int m = (std::min)((std::min)(dxL, dxR), (std::min)(dyT, dyB));
        edge = m == dyB ? Edge::Bottom : m == dyT ? Edge::Top : m == dxL ? Edge::Left : Edge::Right;
    }

    POINT p{};
    switch (edge) {
        case Edge::Bottom: p = {cx - w / 2, (std::min)(work.bottom, anchor.top) - h - margin}; break;
        case Edge::Top:    p = {cx - w / 2, (std::max)(work.top, anchor.bottom) + margin}; break;
        case Edge::Left:   p = {(std::max)(work.left, anchor.right) + margin, cy - h / 2}; break;
        case Edge::Right:  p = {(std::min)(work.right, anchor.left) - w - margin, cy - h / 2}; break;
    }
    p.x = (std::max)(work.left + margin, (std::min)(p.x, work.right - w - margin));
    p.y = (std::max)(work.top + margin, (std::min)(p.y, work.bottom - h - margin));
    return p;
}

}  // namespace

bool Flyout::RegisterWindowClass(HINSTANCE instance) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DROPSHADOW;
    wc.lpfnWndProc = &Flyout::WndProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kFlyoutClass;
    return RegisterClassExW(&wc) != 0;
}

int Flyout::ContentHeightDip() const {
    int h = kPad + kTitleRow + 8 + kBigRow + kCaptionRow + 10 + kBarHeight + 16;
    const auto& list = snapshot_.batteries;
    if (list.empty()) return h + kRow + kPad;
    const bool multi = list.size() > 1;
    for (size_t i = 0; i < list.size(); ++i) {
        if (multi) h += kSubheaderRow;
        h += static_cast<int>(BuildRows(list[i], multi).size()) * kRow;
        if (i + 1 < list.size()) h += kSectionGap;
    }
    return h + kPad;
}

void Flyout::Show(HINSTANCE instance, const RECT& anchor, const BatterySnapshot& snapshot) {
    Close();
    snapshot_ = snapshot;
    light_ = AppsUseLightTheme();

    // Create it 1x1 at the anchor first so it picks up that monitor's DPI
    // (per-monitor DPI awareness v2), then size it properly.
    const int ax = (anchor.left + anchor.right) / 2;
    const int ay = (anchor.top + anchor.bottom) / 2;
    CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, kFlyoutClass, L"Battery health", WS_POPUP,
                    ax, ay, 1, 1, nullptr, nullptr, instance, this);
    if (!hwnd_) return;

    dpi_ = GetDpiForWindow(hwnd_);
    if (dpi_ == 0) dpi_ = 96;

    const BOOL dark = light_ ? FALSE : TRUE;
    DwmSetWindowAttribute(hwnd_, kDwmUseImmersiveDarkMode, &dark, sizeof(dark));
    systemDrawsBorder_ = SUCCEEDED(
        DwmSetWindowAttribute(hwnd_, kDwmWindowCornerPreference, &kDwmCornerRound, sizeof(kDwmCornerRound)));

    CreateFonts();

    // Window title doubles as a short summary for screen readers / Alt+Tab.
    std::wstring summary = L"Battery health: ";
    summary += snapshot_.combinedValid ? FormatPercent1(snapshot_.combinedHealthPercent) : L"unavailable";
    SetWindowTextW(hwnd_, summary.c_str());

    const int w = Scale(kWidth);
    const int h = Scale(ContentHeightDip());
    const POINT pos = PlaceNear(anchor, w, h, Scale(kEdgeMargin));
    SetWindowPos(hwnd_, HWND_TOPMOST, pos.x, pos.y, w, h, SWP_NOACTIVATE);
    ShowWindow(hwnd_, SW_SHOW);
    SetForegroundWindow(hwnd_);
}

void Flyout::Close() {
    if (hwnd_) DestroyWindow(hwnd_);  // WM_DESTROY resets hwnd_ and frees fonts
}

void Flyout::CreateFonts() {
    DestroyFonts();
    fontTitle_ = MakeFont(Scale(14), FW_SEMIBOLD);
    fontBig_ = MakeFont(Scale(40), FW_SEMIBOLD);
    fontBody_ = MakeFont(Scale(14), FW_NORMAL);
    fontSmall_ = MakeFont(Scale(12), FW_NORMAL);
}

void Flyout::DestroyFonts() {
    for (HFONT* f : {&fontTitle_, &fontBig_, &fontBody_, &fontSmall_}) {
        if (*f) { DeleteObject(*f); *f = nullptr; }
    }
}

void Flyout::Paint(HDC dc, const RECT& client) {
    const Palette pal = MakePalette(light_);
    FillSolid(dc, client, pal.background);
    SetBkMode(dc, TRANSPARENT);

    const int left = Scale(kPad);
    const int right = client.right - Scale(kPad);
    int y = Scale(kPad);

    // Title row: "Battery health" ........ "Updated 9:41 PM"
    {
        RECT rc{left, y, right, y + Scale(kTitleRow)};
        DrawTextIn(dc, fontTitle_, pal.text, L"Battery health", rc, DT_LEFT | DT_VCENTER);
        wchar_t time[64] = {};
        GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, nullptr, nullptr, time, 64);
        DrawTextIn(dc, fontSmall_, pal.secondary, std::wstring(L"Updated ") + time, rc, DT_RIGHT | DT_VCENTER);
        y += Scale(kTitleRow + 8);
    }

    // Big number + caption.
    const bool valid = snapshot_.combinedValid;
    {
        RECT rc{left, y, right, y + Scale(kBigRow)};
        DrawTextIn(dc, fontBig_, pal.text, valid ? FormatPercent1(snapshot_.combinedHealthPercent) : L"—",
                   rc, DT_LEFT | DT_VCENTER);
        y += Scale(kBigRow);

        std::wstring caption;
        if (snapshot_.batteries.empty()) caption = L"No battery detected";
        else if (!valid) caption = L"This battery doesn't report its capacity";
        else if (snapshot_.batteries.size() > 1) caption = L"Combined, of original design capacity";
        else caption = L"Of original design capacity";
        RECT cap{left, y, right, y + Scale(kCaptionRow)};
        DrawTextIn(dc, fontSmall_, pal.secondary, caption, cap, DT_LEFT | DT_VCENTER);
        y += Scale(kCaptionRow + 10);
    }

    // Health bar (capped at 100% visually; the number above is never capped).
    {
        RECT track{left, y, right, y + Scale(kBarHeight)};
        FillRounded(dc, track, Scale(kBarHeight), pal.track);
        if (valid) {
            double frac = snapshot_.combinedHealthPercent / 100.0;
            if (frac > 1.0) frac = 1.0;
            if (frac < 0.0) frac = 0.0;
            RECT fill = track;
            fill.right = track.left + static_cast<int>((track.right - track.left) * frac);
            if (fill.right > fill.left) FillRounded(dc, fill, Scale(kBarHeight), pal.accent);
        }
        y += Scale(kBarHeight + 16);
    }

    // Detail rows per battery.
    const auto& list = snapshot_.batteries;
    const bool multi = list.size() > 1;
    for (size_t i = 0; i < list.size(); ++i) {
        const BatteryReading& b = list[i];
        if (multi) {
            std::wstring header = L"Battery " + std::to_wstring(i + 1);
            if (!b.deviceName.empty()) header += L" · " + b.deviceName;
            RECT rc{left, y, right, y + Scale(kSubheaderRow)};
            DrawTextIn(dc, fontTitle_, pal.text, header, rc, DT_LEFT | DT_VCENTER);
            y += Scale(kSubheaderRow);
        }
        for (const Row& row : BuildRows(b, multi)) {
            RECT rc{left, y, right, y + Scale(kRow)};
            DrawTextIn(dc, fontBody_, pal.secondary, row.label, rc, DT_LEFT | DT_VCENTER);
            DrawTextIn(dc, fontBody_, pal.text, row.value, rc, DT_RIGHT | DT_VCENTER);
            y += Scale(kRow);
        }
        if (i + 1 < list.size()) {
            const int mid = y + Scale(kSectionGap) / 2;
            FillSolid(dc, RECT{left, mid, right, mid + (std::max)(1, Scale(1))}, pal.track);
            y += Scale(kSectionGap);
        }
    }

    // Windows 10 has no system border on popups; draw a 1px one.
    if (!systemDrawsBorder_) {
        SetDCBrushColor(dc, pal.border);
        FrameRect(dc, &client, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    }
}

LRESULT CALLBACK Flyout::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        auto* self = static_cast<Flyout*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    auto* self = reinterpret_cast<Flyout*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);
    if (msg == WM_NCDESTROY) {
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
    return self->HandleMessage(hwnd, msg, wParam, lParam);
}

LRESULT Flyout::HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;  // painted in WM_PAINT; avoids flicker

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            RECT client;
            GetClientRect(hwnd, &client);
            // Double-buffer into a memory DC; freed immediately after.
            HDC mem = CreateCompatibleDC(dc);
            HBITMAP bmp = CreateCompatibleBitmap(dc, client.right, client.bottom);
            HGDIOBJ old = SelectObject(mem, bmp);
            Paint(mem, client);
            BitBlt(dc, 0, 0, client.right, client.bottom, mem, 0, 0, SRCCOPY);
            SelectObject(mem, old);
            DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_ACTIVATE:
            if (LOWORD(wParam) == WA_INACTIVE) {
                lastDeactivated_ = GetTickCount64();
                PostMessageW(hwnd, WM_CLOSE, 0, 0);
            }
            return 0;

        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE) {
                PostMessageW(hwnd, WM_CLOSE, 0, 0);
                return 0;
            }
            break;

        case WM_DPICHANGED:
            // Rare while open; simplest correct behaviour is to close.
            PostMessageW(hwnd, WM_CLOSE, 0, 0);
            return 0;

        case WM_SETTINGCHANGE:
            // Light/dark theme switched while open.
            if (lParam && lstrcmpiW(reinterpret_cast<const wchar_t*>(lParam), L"ImmersiveColorSet") == 0) {
                PostMessageW(hwnd, WM_CLOSE, 0, 0);
            }
            break;

        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY:
            DestroyFonts();
            hwnd_ = nullptr;
            snapshot_ = {};
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}
