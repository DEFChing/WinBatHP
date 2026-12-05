// format.h - tiny formatting helpers shared by the tray tooltip and flyout.
#pragma once

#include <cstdio>
#include <string>

// 52000 -> "52,000"
inline std::wstring FormatThousands(unsigned long long value) {
    std::wstring digits = std::to_wstring(value);
    std::wstring out;
    out.reserve(digits.size() + digits.size() / 3);
    for (size_t i = 0; i < digits.size(); ++i) {
        // Comma before every group of three digits counted from the right.
        const size_t remaining = digits.size() - i;
        if (i != 0 && remaining % 3 == 0) out.push_back(L',');
        out.push_back(digits[i]);
    }
    return out;
}

// 86.84 -> "86.8%"
inline std::wstring FormatPercent1(double value) {
    wchar_t buf[32];
    std::swprintf(buf, 32, L"%.1f%%", value);
    return buf;
}

// 86.84 -> 87 (for the tray icon)
inline int RoundPercent(double value) {
    return static_cast<int>(value + 0.5);
}
