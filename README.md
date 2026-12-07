# WinBatHP

A small native C++ app that shows your laptop battery's **health** in the
Windows notification area, as a number next to the clock and the system
battery icon. Click it for a flyout with the details.

- Windows 10 (version 1809 or later) and Windows 11, on x64 and Arm64 laptops
- Pure Win32 + GDI. No .NET, no WinUI/XAML runtime, no third-party libraries
- Runs as a normal user, and never touches the network

## Install

1. Download `WinBatHP-Setup-<version>.exe` from this repository's
   **Releases** page. This is the only official download location.
2. (Optional) Verify the download. See [Verifying a download](#verifying-a-download).
3. Run the installer. It asks for administrator permission once, so it can
   install into `Program Files`. It picks the right build for your PC (x64
   or Arm64) automatically.
4. Choose your options: Start menu shortcut, desktop shortcut, and whether
   WinBatHP should start when you sign in.

### Windows warnings

WinBatHP is a work in progress and its releases are **not code-signed yet**
(see [Unsigned releases](#unsigned-releases)). Windows treats unsigned apps
with extra caution, so you may see one of these:

- **SmartScreen: "Windows protected your PC".** Verify your download first
  (see [Verifying a download](#verifying-a-download)), then click
  **More info → Run anyway**.
- **Smart App Control (Windows 11).** If it's turned on, Windows blocks
  unsigned apps and offers no "run anyway" option. Turning Smart App Control
  off lowers protection for your whole PC, so we don't recommend doing that
  just for WinBatHP.

**Never turn off Microsoft Defender Antivirus to install WinBatHP.** If
Defender or another antivirus flags a file, don't run it. Please report it
in this repository's Issues instead.

### Keeping the icon visible

Windows may put new tray icons in the overflow
(^) area. To keep WinBatHP next to the battery icon:

- Windows 11: Settings → Personalization → Taskbar → *Other system tray icons* → turn on WinBatHP
- Windows 10: Settings → Personalization → Taskbar → *Select which icons appear on the taskbar* → turn on WinBatHP

## Uninstall

- Windows 11: Settings → Apps → Installed apps → WinBatHP → ⋯ → **Uninstall**
- Windows 10: Settings → Apps → Apps & features → WinBatHP → **Uninstall**

The uninstaller closes WinBatHP if it's running, then removes the app, its
shortcuts and its startup entry (for the user running the uninstaller).
WinBatHP stores no other data.

## Using it

| Action | Result |
|---|---|
| Left-click the number (or select it and press Enter) | Opens the flyout. Click elsewhere or press Esc to close it |
| Right-click | **Refresh now**, **Start with Windows**, **Exit** |
| Hover | Tooltip with health and capacities |

## How battery health is calculated

```
health % = full-charge capacity / design capacity × 100
```

Both values come straight from the battery's firmware through the Windows
battery class driver (`IOCTL_BATTERY_QUERY_INFORMATION` →
`BATTERY_INFORMATION.FullChargedCapacity` and `.DesignedCapacity`).

- **The number is what the firmware reports.** WinBatHP doesn't estimate or
  adjust anything. Full-charge capacity is re-learned by the battery over
  charge cycles, so the number can move a little up or down.
- **"Unavailable"** is shown when the firmware doesn't report one of the two
  capacities, or reports them in relative units instead of mWh.
- **Above 100%** is shown as-is if the firmware reports a full-charge
  capacity above design capacity; the flyout labels it "None (above design)"
  under *Capacity lost*.
- **Multiple batteries** are listed separately. The tray number is the
  combined figure: sum of full-charge ÷ sum of design.

## Verifying a download

Each release includes `SHA256SUMS.txt` and a GitHub build-provenance
attestation for every file, proving it was built from this repository by its
GitHub Actions workflow.

```powershell
# 1. The hash must match the line in SHA256SUMS.txt
Get-FileHash .\WinBatHP-Setup-0.1.1.exe -Algorithm SHA256

# 2. It must have been built by this repo's workflow (needs GitHub CLI)
gh attestation verify .\WinBatHP-Setup-0.1.1.exe -R DEFChing/WinBatHP
```

## Unsigned releases

Code signing proves who published a file and that it hasn't been changed
since. WinBatHP doesn't have a code-signing certificate yet, so Windows
can't show a verified publisher. Instead, every release can be checked in
these ways:

- **Open source.** All the code is in this repository under the MIT license.
- **Built only by GitHub Actions** on GitHub's own servers, from the tagged
  commit. Nothing is built or uploaded by hand.
- **Build-provenance attestations** for every file, signed by GitHub, so you
  can confirm a file came from this repository's workflow
  (see [Verifying a download](#verifying-a-download)).
- **SHA-256 checksums** in `SHA256SUMS.txt` on every release.
- **Releases can't be changed after publishing.** Files and tags of a
  published release are locked.

The app itself is also built to do as little as possible: no network
access, no administrator rights while running, and a small, read-only use of
Windows battery data. See [Security design](#security-design).

## Privacy policy

WinBatHP does not send any information to other computers or networks. It
has no telemetry, no update checks and no network code. It reads battery
data from Windows and, only if you turn on *Start with Windows*, writes one
per-user registry value:
`HKCU\Software\Microsoft\Windows\CurrentVersion\Run\WinBatHP`.

## Security design

| Risk | Mitigation |
|---|---|
| A bug becoming an admin-level bug | The app's manifest is `asInvoker` and it never elevates. The installer launches it with `runasoriginaluser`, so it starts as the normal user even right after an admin install. Battery devices are opened read-only |
| Someone replacing the exe | Installed only into `Program Files` (the folder can't be changed), which needs admin rights to modify |
| DLL planting | `SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32)` plus an image-load mitigation policy (no remote / low-integrity images, prefer System32). Only system DLLs are imported |
| Memory-corruption exploits | MSVC `/sdl` (`/GS`), Control Flow Guard, ASLR (`/DYNAMICBASE /HIGHENTROPYVA`), DEP (`/NXCOMPAT`), CET shadow stacks (`/CETCOMPAT`, x64), heap termination on corruption |
| Malicious updates | No network access, no auto-updater, no telemetry |
| Untrusted input | No files, command-line options, IPC or sockets. Firmware strings are length-bounded and filtered |
| Autostart hijack | The startup entry is a fully quoted path to the installed exe |
| Tampered or fake downloads | Built only by GitHub Actions; SHA-256 checksums and signed build-provenance attestations for every file; draft releases reviewed before publishing. Not yet Authenticode-signed (see [Unsigned releases](#unsigned-releases)) |
| Tampered build tools | CI refuses to run the Inno Setup compiler unless its Authenticode signature is valid |

A local app can't protect itself from malware that already runs as admin.

## Resource-use design

- **Event-driven.** The process sleeps in `GetMessage()` and wakes only for
  AC/DC power changes, resume from sleep, user clicks, and a periodic
  refresh (`SetCoalescableTimer`, so Windows can batch the wake-up). There is
  no polling loop.
- **EcoQoS / power throttling.** WinBatHP asks Windows to schedule it on the
  most power-efficient path.
- **Nothing held while hidden.** The flyout window, fonts and back-buffer are
  created on open and destroyed on close.
- **Redraw only on change.** The tray icon is regenerated only when the
  number, icon size or taskbar theme changes.
- **Small runtime.** Static C++ runtime + system Universal CRT ("hybrid
  CRT"), segment heap, no framework runtimes.

Use Task Manager, Resource Monitor or Windows Performance Recorder to measure
actual CPU, memory and wake-ups on your machine.

## Building

Requirements: Visual Studio 2022 or later with the **Desktop development with
C++** workload (includes CMake and the Windows SDK), plus the *MSVC ARM64
build tools* component for Arm64 builds. For the installer: Inno Setup 6.3+
or 7.

```powershell
# App
cmake -S . -B build-x64 -A x64
cmake --build build-x64 --config Release
cmake -S . -B build-arm64 -A ARM64
cmake --build build-arm64 --config Release

# Installer: needs both exes in dist\
mkdir dist
copy build-x64\Release\WinBatHP.exe dist\WinBatHP-x64.exe
copy build-arm64\Release\WinBatHP.exe dist\WinBatHP-ARM64.exe
& "C:\Program Files\Inno Setup 7\ISCC.exe" /DAppVersion=0.1.1 installer\WinBatHP.iss
# -> dist\WinBatHP-Setup-0.1.1.exe
```

The version lives in one place, the `VERSION` file. CMake reads it for the
exe's version info, CI passes it to the installer, and release tags must
match it (`v0.1.1` for `0.1.1`).

## Project layout

```
src/battery.*      battery enumeration and health calculation (IOCTLs)
src/tray_icon.*    number-as-icon rendering and Shell_NotifyIcon wrapper
src/flyout.*       popup window (GDI, Win10/Win11 styling, taskbar-edge aware)
src/settings.*     theme detection and "Start with Windows"
src/main.cpp       app shell: hardening, events, menu
res/               icon, manifest, version resource
installer/         Inno Setup script (installer + uninstaller)
tools/make_icon.py regenerates res/app.ico
```

## License

[MIT](LICENSE) © 2026 DEFChing
