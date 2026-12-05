// tray_icon.h - the notification-area icon that shows the health number.
#pragma once

#include <windows.h>
#include <shellapi.h>

#include <string>

// Renders the tray icon: `text` (e.g. L"82") in the top part and a small
// heart below it, both in the taskbar's text colour, as an alpha-blended
// icon of `sizePx` pixels. Uses plain GDI: no extra DLLs are loaded.
// Caller owns the returned HICON (DestroyIcon).
HICON CreateNumberIcon(const std::wstring& text, int sizePx, bool lightTaskbar);

class TrayIcon {
public:
    // Adds the icon. Call again after "TaskbarCreated" (Explorer restarted).
    bool Add(HWND owner, UINT callbackMessage, HICON icon, const std::wstring& tooltip);
    bool Update(HICON icon, const std::wstring& tooltip);
    void Remove();

    // Screen rectangle of the icon, used to anchor the flyout.
    // Fails when the icon is in the overflow area; caller falls back to the cursor.
    bool GetRect(RECT& out) const;

private:
    NOTIFYICONDATAW nid_{};
    bool added_ = false;
};
