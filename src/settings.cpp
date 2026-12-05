#include "settings.h"

#include <windows.h>

#include <string>

namespace {

constexpr wchar_t kPersonalizeKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";
constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValue[] = L"WinBatHP";

bool ReadDword(const wchar_t* key, const wchar_t* value, DWORD& out) {
    DWORD size = sizeof(out);
    return RegGetValueW(HKEY_CURRENT_USER, key, value, RRF_RT_REG_DWORD, nullptr, &out, &size) == ERROR_SUCCESS;
}

// Quoted full path of the running exe, e.g. "C:\Program Files\WinBatHP\WinBatHP.exe".
// Quoting matters: an unquoted path with spaces is a classic hijack vector.
std::wstring QuotedExePath() {
    std::wstring path(MAX_PATH, L'\0');
    for (;;) {
        const DWORD len = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (len == 0) return {};
        if (len < path.size()) { path.resize(len); break; }
        if (path.size() >= 32768) return {};
        path.resize(path.size() * 2);
    }
    return L"\"" + path + L"\"";
}

}  // namespace

bool SystemUsesLightTheme() {
    DWORD v = 0;
    return ReadDword(kPersonalizeKey, L"SystemUsesLightTheme", v) && v != 0;
}

bool AppsUseLightTheme() {
    DWORD v = 1;
    if (!ReadDword(kPersonalizeKey, L"AppsUseLightTheme", v)) return true;
    return v != 0;
}

bool IsAutostartEnabled() {
    wchar_t buffer[1024] = {};
    DWORD size = sizeof(buffer);
    if (RegGetValueW(HKEY_CURRENT_USER, kRunKey, kRunValue, RRF_RT_REG_SZ, nullptr, buffer, &size) != ERROR_SUCCESS) {
        return false;
    }
    // Only report "enabled" if the entry points at *this* exe, so a stale or
    // tampered entry is visible to the user as "off" and gets rewritten.
    return _wcsicmp(buffer, QuotedExePath().c_str()) == 0;
}

bool SetAutostartEnabled(bool enabled) {
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) != ERROR_SUCCESS) {
        return false;
    }
    LSTATUS rc;
    if (enabled) {
        const std::wstring cmd = QuotedExePath();
        if (cmd.empty()) { RegCloseKey(key); return false; }
        rc = RegSetValueExW(key, kRunValue, 0, REG_SZ, reinterpret_cast<const BYTE*>(cmd.c_str()),
                            static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
    } else {
        rc = RegDeleteValueW(key, kRunValue);
        if (rc == ERROR_FILE_NOT_FOUND) rc = ERROR_SUCCESS;
    }
    RegCloseKey(key);
    return rc == ERROR_SUCCESS;
}
