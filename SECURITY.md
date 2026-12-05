# Security policy

## Reporting a vulnerability

Please **do not** open a public issue for security problems. Use GitHub's
private reporting instead: **Security → Report a vulnerability** on this
repository. Include your Windows version, the WinBatHP version, and steps to
reproduce.

## Official downloads

The only official files are the ones attached to releases on this
repository's **Releases** page. Copies from anywhere else are not supported
and may have been modified. See "Verifying a download" in the README.

## What WinBatHP does and doesn't do

- Reads battery information from the Windows battery driver (read-only).
- The installer writes to `Program Files`, creates the shortcuts you choose,
  and registers an uninstaller in Settings → Apps.
- Writes one registry value, only if you turn on *Start with Windows*
  (in the installer or the tray menu):
  `HKCU\Software\Microsoft\Windows\CurrentVersion\Run\WinBatHP`.
- The app itself never asks for administrator rights.
- Never connects to the network; no telemetry, no auto-updater.
