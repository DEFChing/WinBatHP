// battery.cpp - battery enumeration via the battery class driver.
//
// Based on Microsoft's documented pattern "Enumerating Battery Devices":
//   SetupDiGetClassDevs -> SetupDiEnumDeviceInterfaces -> CreateFile ->
//   IOCTL_BATTERY_QUERY_TAG -> IOCTL_BATTERY_QUERY_INFORMATION / _STATUS
//
// All three IOCTLs are defined with FILE_READ_ACCESS, so the device is
// opened with GENERIC_READ only (least privilege; no admin needed).

#include "battery.h"

#include <windows.h>
#include <winioctl.h>  // CTL_CODE etc. (excluded by WIN32_LEAN_AND_MEAN)
#include <setupapi.h>
#include <batclass.h>

#include <memory>

namespace {

// GUID_DEVICE_BATTERY {72631E54-78A4-11D0-BCF7-00AA00B7B32A}.
// Defined locally so we don't depend on initguid.h ordering tricks.
constexpr GUID kBatteryInterfaceGuid = {
    0x72631e54, 0x78a4, 0x11d0, {0xbc, 0xf7, 0x00, 0xaa, 0x00, 0xb7, 0xb3, 0x2a}};

// RAII wrappers so every early return still cleans up.
struct DevInfoDeleter {
    void operator()(void* h) const { SetupDiDestroyDeviceInfoList(static_cast<HDEVINFO>(h)); }
};
using DevInfoHandle = std::unique_ptr<void, DevInfoDeleter>;

struct FileHandle {
    HANDLE h = INVALID_HANDLE_VALUE;
    explicit FileHandle(HANDLE handle) : h(handle) {}
    ~FileHandle() { if (h != INVALID_HANDLE_VALUE) CloseHandle(h); }
    FileHandle(const FileHandle&) = delete;
    FileHandle& operator=(const FileHandle&) = delete;
    bool valid() const { return h != INVALID_HANDLE_VALUE; }
};

// Queries one of the string information levels (device name, manufacturer).
// Returns an empty string if the firmware doesn't report it.
std::wstring QueryString(HANDLE battery, ULONG tag, BATTERY_QUERY_INFORMATION_LEVEL level) {
    BATTERY_QUERY_INFORMATION bqi{};
    bqi.BatteryTag = tag;
    bqi.InformationLevel = level;

    wchar_t buffer[128] = {};
    DWORD bytes = 0;
    if (!DeviceIoControl(battery, IOCTL_BATTERY_QUERY_INFORMATION, &bqi, sizeof(bqi),
                         buffer, sizeof(buffer) - sizeof(wchar_t), &bytes, nullptr)) {
        return {};
    }
    buffer[ARRAYSIZE(buffer) - 1] = L'\0';  // never trust firmware to terminate
    return buffer;
}

std::wstring ChemistryToString(const UCHAR chem[4]) {
    std::wstring out;
    for (int i = 0; i < 4; ++i) {
        const UCHAR c = chem[i];
        if (c >= 0x20 && c < 0x7f) out.push_back(static_cast<wchar_t>(c));  // printable ASCII only
    }
    return out;
}

bool ReadOne(const wchar_t* devicePath, BatteryReading& out) {
    FileHandle battery(CreateFileW(devicePath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                   nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!battery.valid()) return false;

    // 1. Get the battery tag (0 timeout = don't wait if no battery is inserted).
    DWORD wait = 0;
    ULONG tag = 0;
    DWORD bytes = 0;
    if (!DeviceIoControl(battery.h, IOCTL_BATTERY_QUERY_TAG, &wait, sizeof(wait),
                         &tag, sizeof(tag), &bytes, nullptr) || tag == 0) {
        return false;
    }

    // 2. Static information: design / full-charge capacity, cycle count.
    BATTERY_QUERY_INFORMATION bqi{};
    bqi.BatteryTag = tag;
    bqi.InformationLevel = BatteryInformation;
    BATTERY_INFORMATION info{};
    if (!DeviceIoControl(battery.h, IOCTL_BATTERY_QUERY_INFORMATION, &bqi, sizeof(bqi),
                         &info, sizeof(info), &bytes, nullptr)) {
        return false;
    }

    // Skip UPS units and other non-system batteries.
    if (!(info.Capabilities & BATTERY_SYSTEM_BATTERY)) return false;

    out.chemistry = ChemistryToString(info.Chemistry);
    out.cycleCount = info.CycleCount;

    // BATTERY_CAPACITY_RELATIVE means capacities are in arbitrary relative
    // units, not mWh, so a health ratio from them would be meaningless.
    const bool relative = (info.Capabilities & BATTERY_CAPACITY_RELATIVE) != 0;
    const bool designKnown = info.DesignedCapacity != 0 && info.DesignedCapacity != BATTERY_UNKNOWN_CAPACITY;
    const bool fullKnown = info.FullChargedCapacity != 0 && info.FullChargedCapacity != BATTERY_UNKNOWN_CAPACITY;

    if (designKnown) out.designCapacity = info.DesignedCapacity;
    if (fullKnown) out.fullChargeCapacity = info.FullChargedCapacity;

    out.healthValid = !relative && designKnown && fullKnown;
    if (out.healthValid) {
        out.healthPercent = 100.0 * static_cast<double>(info.FullChargedCapacity) /
                            static_cast<double>(info.DesignedCapacity);
    }

    // 3. Dynamic status: remaining capacity and power state.
    BATTERY_WAIT_STATUS bws{};
    bws.BatteryTag = tag;  // Timeout 0 = return current status immediately
    BATTERY_STATUS status{};
    if (DeviceIoControl(battery.h, IOCTL_BATTERY_QUERY_STATUS, &bws, sizeof(bws),
                        &status, sizeof(status), &bytes, nullptr)) {
        out.onAc = (status.PowerState & BATTERY_POWER_ON_LINE) != 0;
        out.charging = (status.PowerState & BATTERY_CHARGING) != 0;
        if (status.Capacity != BATTERY_UNKNOWN_CAPACITY && !relative) {
            out.remainingCapacity = status.Capacity;
            if (fullKnown) {
                out.chargeValid = true;
                out.chargePercent = 100.0 * static_cast<double>(status.Capacity) /
                                    static_cast<double>(info.FullChargedCapacity);
                if (out.chargePercent > 100.0) out.chargePercent = 100.0;
            }
        }
    }

    // 4. Optional strings (many firmwares leave these empty).
    out.deviceName = QueryString(battery.h, tag, BatteryDeviceName);
    out.manufacturer = QueryString(battery.h, tag, BatteryManufactureName);
    return true;
}

}  // namespace

BatterySnapshot ReadBatteries() {
    BatterySnapshot snap;

    HDEVINFO raw = SetupDiGetClassDevsW(&kBatteryInterfaceGuid, nullptr, nullptr,
                                        DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (raw == INVALID_HANDLE_VALUE) return snap;
    DevInfoHandle devInfo(raw);

    // Hard upper bound so a misbehaving driver can't make us loop forever.
    for (DWORD index = 0; index < 16; ++index) {
        SP_DEVICE_INTERFACE_DATA did{};
        did.cbSize = sizeof(did);
        if (!SetupDiEnumDeviceInterfaces(raw, nullptr, &kBatteryInterfaceGuid, index, &did)) {
            break;  // ERROR_NO_MORE_ITEMS
        }

        DWORD required = 0;
        SetupDiGetDeviceInterfaceDetailW(raw, &did, nullptr, 0, &required, nullptr);
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || required < sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W)) {
            continue;
        }

        std::unique_ptr<BYTE[]> buffer(new (std::nothrow) BYTE[required]());
        if (!buffer) continue;
        auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buffer.get());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!SetupDiGetDeviceInterfaceDetailW(raw, &did, detail, required, &required, nullptr)) {
            continue;
        }

        BatteryReading reading;
        if (ReadOne(detail->DevicePath, reading)) {
            snap.batteries.push_back(std::move(reading));
        }
    }

    for (const auto& b : snap.batteries) {
        if (!b.healthValid) continue;
        snap.totalDesign += b.designCapacity;
        snap.totalFullCharge += b.fullChargeCapacity;
    }
    if (snap.totalDesign > 0) {
        snap.combinedValid = true;
        snap.combinedHealthPercent = 100.0 * static_cast<double>(snap.totalFullCharge) /
                                     static_cast<double>(snap.totalDesign);
    }
    return snap;
}
