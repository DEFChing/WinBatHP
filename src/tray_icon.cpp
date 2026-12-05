#include "tray_icon.h"

#include <algorithm>
#include <cwchar>
#include <vector>

namespace {

constexpr UINT kIconId = 1;

// Icon layout, as fractions of the icon size: the number sits in the top
// part, a small heart (same colour) below it.
constexpr double kTextBoxHeight = 0.58;
constexpr double kHeartWidth = 0.44;
constexpr double kHeartHeight = 0.34;

// Heart curve (x^2 + y^2 - 1)^3 - x^2 y^3 <= 0 spans x in [-1.139, 1.139]
// and y in [-1, 1.236] (y pointing up).
constexpr double kHeartHalfWidth = 1.139;
constexpr double kHeartTop = 1.236;
constexpr double kHeartBottom = 1.0;

void CopyTooltip(NOTIFYICONDATAW& nid, const std::wstring& tip) {
    // szTip is a fixed 128-char buffer; truncate safely.
    wcsncpy_s(nid.szTip, tip.c_str(), _TRUNCATE);
}

BITMAPINFO MakeDibInfo(int size) {
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = size;
    bmi.bmiHeader.biHeight = -size;  // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    return bmi;
}

// Text coverage cropped to the pixels actually drawn, so the layout is based
// on the real glyph shapes rather than font metrics (which include padding).
struct TextInk {
    std::vector<BYTE> coverage;
    int width = 0;
    int height = 0;
};

// Renders `text` white-on-black with grayscale anti-aliasing (ClearType
// would leave colour fringes on a transparent icon) and crops to the ink.
bool RenderTextInk(HDC mem, const std::wstring& text, int fontPx, int canvas, TextInk& out) {
    BITMAPINFO bmi = MakeDibInfo(canvas);
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(mem, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp || !bits) {
        if (bmp) DeleteObject(bmp);
        return false;
    }
    HFONT font = CreateFontW(-fontPx, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                             DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    if (!font) {
        DeleteObject(bmp);
        return false;
    }

    HGDIOBJ oldBmp = SelectObject(mem, bmp);
    HGDIOBJ oldFont = SelectObject(mem, font);
    SetBkMode(mem, TRANSPARENT);
    SetTextColor(mem, RGB(255, 255, 255));
    TextOutW(mem, 1, 1, text.c_str(), static_cast<int>(text.size()));
    GdiFlush();

    // Find the bounding box of drawn pixels (text is white, so check one channel).
    const auto* px = static_cast<const BYTE*>(bits);
    int left = canvas, top = canvas, right = -1, bottom = -1;
    for (int y = 0; y < canvas; ++y) {
        for (int x = 0; x < canvas; ++x) {
            if (px[(y * canvas + x) * 4]) {
                if (x < left) left = x;
                if (x > right) right = x;
                if (y < top) top = y;
                if (y > bottom) bottom = y;
            }
        }
    }

    // Ink touching the canvas edge means it was clipped; treat as a failed fit.
    const bool ok = right >= 0 && right < canvas - 1 && bottom < canvas - 1;
    if (ok) {
        out.width = right - left + 1;
        out.height = bottom - top + 1;
        out.coverage.assign(static_cast<size_t>(out.width) * out.height, 0);
        for (int y = 0; y < out.height; ++y) {
            for (int x = 0; x < out.width; ++x) {
                out.coverage[static_cast<size_t>(y) * out.width + x] = px[((top + y) * canvas + left + x) * 4];
            }
        }
    }

    SelectObject(mem, oldFont);
    SelectObject(mem, oldBmp);
    DeleteObject(font);
    DeleteObject(bmp);
    return ok;
}

// Anti-aliased heart coverage for one pixel, 4x4 supersampled.
BYTE HeartCoverage(int px, int py, double cx, double cy, double kx, double ky) {
    constexpr int kSamples = 4;
    int hits = 0;
    for (int sy = 0; sy < kSamples; ++sy) {
        for (int sx = 0; sx < kSamples; ++sx) {
            const double x = (px + (sx + 0.5) / kSamples - cx) / kx;
            const double y = (cy - (py + (sy + 0.5) / kSamples)) / ky;
            const double a = x * x + y * y - 1.0;
            if (a * a * a - x * x * y * y * y <= 0.0) ++hits;
        }
    }
    return static_cast<BYTE>(255 * hits / (kSamples * kSamples));
}

}  // namespace

HICON CreateNumberIcon(const std::wstring& text, int sizePx, bool lightTaskbar) {
    const int size = sizePx < 16 ? 16 : sizePx;
    std::vector<BYTE> alpha(static_cast<size_t>(size) * size, 0);

    // 1. The number: largest bold font whose ink fits the top box.
    const int boxHeight = static_cast<int>(size * kTextBoxHeight);
    HDC mem = CreateCompatibleDC(nullptr);
    if (!mem) return nullptr;
    TextInk ink;
    for (int fontPx = size; fontPx >= 5; --fontPx) {
        TextInk candidate;
        if (!RenderTextInk(mem, text, fontPx, size * 2 + 4, candidate)) continue;
        ink = std::move(candidate);
        if (ink.width <= size && ink.height <= boxHeight) break;
    }
    DeleteDC(mem);

    // Integer offsets keep the font's pixel hinting crisp.
    const int ox = (std::max)(0, (size - ink.width) / 2);
    const int oy = (std::max)(0, (boxHeight - ink.height) / 2);
    for (int y = 0; y < ink.height && oy + y < size; ++y) {
        for (int x = 0; x < ink.width && ox + x < size; ++x) {
            alpha[static_cast<size_t>(oy + y) * size + ox + x] = ink.coverage[static_cast<size_t>(y) * ink.width + x];
        }
    }

    // 2. The heart: centred, tip on the bottom edge.
    const double kx = kHeartWidth * size / (2.0 * kHeartHalfWidth);
    const double ky = kHeartHeight * size / (kHeartTop + kHeartBottom);
    const double cx = size / 2.0;
    const double cy = size - 0.5 - kHeartBottom * ky;
    const int heartTop = static_cast<int>(cy - kHeartTop * ky) - 1;
    for (int y = (std::max)(0, heartTop); y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            BYTE& a = alpha[static_cast<size_t>(y) * size + x];
            a = (std::max)(a, HeartCoverage(x, y, cx, cy, kx, ky));
        }
    }

    // 3. Premultiplied 32-bit colour bitmap in the taskbar's text colour
    //    (black on a light taskbar, white on a dark one).
    BITMAPINFO bmi = MakeDibInfo(size);
    void* bits = nullptr;
    HBITMAP color = CreateDIBSection(nullptr, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!color || !bits) {
        if (color) DeleteObject(color);
        return nullptr;
    }
    const BYTE level = lightTaskbar ? 0 : 255;
    auto* px = static_cast<BYTE*>(bits);
    for (size_t i = 0; i < alpha.size(); ++i, px += 4) {
        const BYTE value = static_cast<BYTE>(level * alpha[i] / 255);
        px[0] = px[1] = px[2] = value;
        px[3] = alpha[i];
    }

    // The mask is ignored for 32-bit icons with alpha, but must exist.
    const int stride = ((size + 15) / 16) * 2;
    std::vector<BYTE> maskBits(static_cast<size_t>(stride) * size, 0);
    HBITMAP mask = CreateBitmap(size, size, 1, 1, maskBits.data());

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
