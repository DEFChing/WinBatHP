#include "tray_icon.h"

#include <cstring>
#include <cwchar>
#include <vector>

namespace {

constexpr UINT kIconId = 1;

void CopyTooltip(NOTIFYICONDATAW& nid, const std::wstring& tip) {
    // szTip is a fixed 128-char buffer; truncate safely.
    wcsncpy_s(nid.szTip, tip.c_str(), _TRUNCATE);
}

}  // namespace

HICON CreateNumberIcon(const std::wstring& text, int sizePx, bool lightTaskbar) {
    if (sizePx < 8) sizePx = 8;

    // 32-bit top-down DIB we can read back pixel by pixel.
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = sizePx;
    bmi.bmiHeader.biHeight = -sizePx;  // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    void* bits = nullptr;
    HBITMAP color = CreateDIBSection(screen, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screen);
    if (!mem || !color || !bits) {
        if (color) DeleteObject(color);
        if (mem) DeleteDC(mem);
        return nullptr;
    }

    HGDIOBJ oldBmp = SelectObject(mem, color);
    std::memset(bits, 0, static_cast<size_t>(sizePx) * sizePx * 4);

    // Pick the largest font height at which the text still fits the width.
    // Grayscale anti-aliasing (not ClearType): ClearType needs an opaque
    // background and would leave colour fringes on a transparent icon.
    HFONT font = nullptr;
    for (int h = sizePx; h >= 6; --h) {
        HFONT candidate = CreateFontW(-h, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                      OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                                      DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        if (!candidate) continue;
        HGDIOBJ prev = SelectObject(mem, candidate);
        SIZE extent{};
        GetTextExtentPoint32W(mem, text.c_str(), static_cast<int>(text.size()), &extent);
        SelectObject(mem, prev);
        if (extent.cx <= sizePx) { font = candidate; break; }
        DeleteObject(candidate);
    }

    HGDIOBJ oldFont = font ? SelectObject(mem, font) : nullptr;
    SetBkMode(mem, TRANSPARENT);
    SetTextColor(mem, RGB(255, 255, 255));
    RECT rc{0, 0, sizePx, sizePx};
    DrawTextW(mem, text.c_str(), static_cast<int>(text.size()), &rc,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    GdiFlush();

    // Convert white-on-black coverage into premultiplied alpha in the
    // taskbar's text colour (black on a light taskbar, white on a dark one).
    const BYTE level = lightTaskbar ? 0 : 255;
    auto* px = static_cast<BYTE*>(bits);
    for (int i = 0; i < sizePx * sizePx; ++i, px += 4) {
        const BYTE coverage = px[0];  // text was drawn in pure white, so B = G = R
        const BYTE value = static_cast<BYTE>(level * coverage / 255);
        px[0] = px[1] = px[2] = value;
        px[3] = coverage;
    }

    if (oldFont) SelectObject(mem, oldFont);
    if (font) DeleteObject(font);
    SelectObject(mem, oldBmp);
    DeleteDC(mem);

    // The mask is ignored for 32-bit icons with alpha, but must exist.
    const int stride = ((sizePx + 15) / 16) * 2;
    std::vector<BYTE> maskBits(static_cast<size_t>(stride) * sizePx, 0);
    HBITMAP mask = CreateBitmap(sizePx, sizePx, 1, 1, maskBits.data());

    ICONINFO ii{};
    ii.fIcon = TRUE;
    ii.hbmColor = color;
    ii.hbmMask = mask;
    HICON icon = CreateIconIndirect(&ii);

    DeleteObject(color);
    if (mask) DeleteObject(mask);
    return icon;
}

bool TrayIcon::Add(HWND owner, UINT callbackMessage, HICON icon, const std::wstring& tooltip) {
    nid_ = {};
    nid_.cbSize = sizeof(nid_);
    nid_.hWnd = owner;
    nid_.uID = kIconId;
    nid_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    nid_.uCallbackMessage = callbackMessage;
    nid_.hIcon = icon;
    CopyTooltip(nid_, tooltip);

    added_ = Shell_NotifyIconW(NIM_ADD, &nid_) != FALSE;
    if (added_) {
        // Version 4: NIN_SELECT / WM_CONTEXTMENU in LOWORD(lParam),
        // anchor coordinates in wParam.
        nid_.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &nid_);
    }
    return added_;
}

bool TrayIcon::Update(HICON icon, const std::wstring& tooltip) {
    if (!added_) return false;
    nid_.uFlags = NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    nid_.hIcon = icon;
    CopyTooltip(nid_, tooltip);
    return Shell_NotifyIconW(NIM_MODIFY, &nid_) != FALSE;
}

void TrayIcon::Remove() {
    if (!added_) return;
    Shell_NotifyIconW(NIM_DELETE, &nid_);
    added_ = false;
}

bool TrayIcon::GetRect(RECT& out) const {
    if (!added_) return false;
    NOTIFYICONIDENTIFIER id{};
    id.cbSize = sizeof(id);
    id.hWnd = nid_.hWnd;
    id.uID = nid_.uID;
    return SUCCEEDED(Shell_NotifyIconGetRect(&id, &out));
}
