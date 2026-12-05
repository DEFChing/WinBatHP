// flyout.h - the popup shown when the tray icon is clicked.
//
// Created on open and destroyed on close, so it holds no fonts, bitmaps or
// window resources while hidden. Drawn with plain GDI (no XAML / WinUI /
// Direct2D runtime), which works the same on Windows 10 and 11. On Windows
// 11 it also gets the system's rounded corners.
#pragma once

#include <windows.h>

#include "battery.h"

class Flyout {
public:
    static bool RegisterWindowClass(HINSTANCE instance);

    // anchor = tray icon rectangle in screen coordinates.
    void Show(HINSTANCE instance, const RECT& anchor, const BatterySnapshot& snapshot);
    void Close();
    bool IsOpen() const { return hwnd_ != nullptr; }

    // Tick count when the flyout last lost focus. Clicking the tray icon
    // while the flyout is open first deactivates (closes) it, then delivers
    // the click; the app uses this to treat that click as "close", not "reopen".
    ULONGLONG LastDeactivatedTick() const { return lastDeactivated_; }

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    int Scale(int dip) const { return MulDiv(dip, static_cast<int>(dpi_), 96); }
    int ContentHeightDip() const;
    void CreateFonts();
    void DestroyFonts();
    void Paint(HDC dc, const RECT& client);

    HWND hwnd_ = nullptr;
    BatterySnapshot snapshot_;
    UINT dpi_ = 96;
    bool light_ = false;
    bool systemDrawsBorder_ = false;  // true on Windows 11 (DWM rounded corners)
    ULONGLONG lastDeactivated_ = 0;

    HFONT fontTitle_ = nullptr;
    HFONT fontBig_ = nullptr;
    HFONT fontBody_ = nullptr;
    HFONT fontSmall_ = nullptr;
};
