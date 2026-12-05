// battery.h - reads battery capacity data straight from the Windows battery
// class driver (IOCTL_BATTERY_*). Pure Win32: no WinRT, no WMI, no COM.
#pragma once

#include <string>
#include <vector>

struct BatteryReading {
    std::wstring deviceName;     // e.g. "5B10W13930" (may be empty if not reported)
    std::wstring manufacturer;   // may be empty if not reported
    std::wstring chemistry;      // e.g. "LION" / "LiP" (4 chars from firmware)

    unsigned long designCapacity = 0;      // mWh
    unsigned long fullChargeCapacity = 0;  // mWh
    unsigned long remainingCapacity = 0;   // mWh, 0 if unknown
    unsigned long cycleCount = 0;          // 0 = not reported by firmware

    bool onAc = false;
    bool charging = false;

    // True only when both capacities are reported in absolute units (mWh)
    // and are non-zero. When false, the UI shows "Unavailable" instead of a
    // made-up number.
    bool healthValid = false;
    double healthPercent = 0.0;            // full / design * 100

    bool chargeValid = false;
    double chargePercent = 0.0;            // remaining / full * 100
};

struct BatterySnapshot {
    std::vector<BatteryReading> batteries;

    // Combined figure across all batteries with valid data:
    // sum(full) / sum(design) * 100.
    bool combinedValid = false;
    double combinedHealthPercent = 0.0;
    unsigned long long totalDesign = 0;
    unsigned long long totalFullCharge = 0;
};

// Enumerates all system batteries and reads their current data.
// Cheap: a handful of DeviceIoControl calls per battery. Call it on
// startup, on power events, and when the flyout opens; never in a loop.
BatterySnapshot ReadBatteries();
