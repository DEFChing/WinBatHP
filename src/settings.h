// settings.h - small helpers for system theme and "Start with Windows".
#pragma once

// True when the taskbar/system UI uses the light theme (Windows 10 1903+ / 11).
// Older Windows 10 builds have no setting and a dark taskbar, so the default is false.
bool SystemUsesLightTheme();

// True when apps use the light theme (used for the flyout background).
bool AppsUseLightTheme();

// "Start with Windows" is a per-user value under
// HKCU\Software\Microsoft\Windows\CurrentVersion\Run, pointing at this exe.
// No admin rights needed, and it is only ever written when the user
// toggles it from the tray menu.
bool IsAutostartEnabled();
bool SetAutostartEnabled(bool enabled);
