# TrafficMonitorPlus

A Windows taskbar monitor for live network speed, CPU, GPU, and memory. Open **Quick Panel** for per-app activity, processes, and storage without leaving the taskbar.

TrafficMonitorPlus is developed and maintained by **Yashwant Mandal**. Its taskbar monitoring concept draws on [TrafficMonitor by zhongyang219 and its contributors](https://github.com/zhongyang219/TrafficMonitor). See [Project origins and credits](#project-origins-and-credits) for how the projects relate.

[![Sponsor TrafficMonitorPlus](https://img.shields.io/badge/Sponsor-TrafficMonitorPlus-EA4AAA?logo=githubsponsors&logoColor=white)](#support)

![TrafficMonitorPlus demo showing live taskbar readings, the top RAM processes, today's network totals, and the display menu](docs/screenshots/trafficmonitorplus-demo.gif)

## Download and install

[**Download 2.0.7 Setup EXE**](https://github.com/yashwantmandal26/TrafficMonitorPlus/releases/download/v2.0.7/TrafficMonitorPlus-2.0.7-Setup-x64.exe) · [Portable ZIP](https://github.com/yashwantmandal26/TrafficMonitorPlus/releases/download/v2.0.7/TrafficMonitorPlus-2.0.7-windows-x64.zip) · [SHA-256 checksums](https://github.com/yashwantmandal26/TrafficMonitorPlus/releases/download/v2.0.7/SHA256SUMS.txt) · [Release notes](https://github.com/yashwantmandal26/TrafficMonitorPlus/releases/tag/v2.0.7)

### Quick install via PowerShell or CMD

These commands download the latest stable Setup EXE from GitHub, compare it with the release's SHA-256 checksum, and run the installer. Approve the Windows UAC prompt when shown.

**PowerShell**
```powershell
irm https://raw.githubusercontent.com/yashwantmandal26/TrafficMonitorPlus/master/scripts/web-install.ps1 | iex
```

**Command Prompt (CMD)**
```cmd
powershell -NoProfile -ExecutionPolicy Bypass -Command "irm https://raw.githubusercontent.com/yashwantmandal26/TrafficMonitorPlus/master/scripts/web-install.ps1 | iex"
```

To save the 2.0.7 installer to the current directory, run this in either shell.

```cmd
curl.exe --fail --location --remote-name https://github.com/yashwantmandal26/TrafficMonitorPlus/releases/download/v2.0.7/TrafficMonitorPlus-2.0.7-Setup-x64.exe
```

### Manual Setup EXE

1. Download **TrafficMonitorPlus-2.0.7-Setup-x64.exe** from the release.
2. Open the setup wizard from your normal Windows session and approve the administrator prompt. The required Microsoft Visual C++ runtime is bundled. Select the optional PawnIO driver during setup if you need advanced temperature readings.
3. Launch TrafficMonitorPlus from the Start menu. Click the taskbar monitor to open Quick Panel; right-click for Settings and Exit.

Requires **Windows 10 version 1809 or later / Windows 11, x64**. Native ARM64 and 32-bit builds are not provided. The installer is currently unsigned; no verified publisher signing certificate is configured. Hardware sensor availability varies by device and driver.

### Portable option

Extract the **entire ZIP** so the application, its `.exe.config`, and bundled libraries stay together. If the Microsoft Visual C++ x64 runtime is missing, run the signed runtime installer in `prerequisites` first. Launch `TrafficMonitorPlus.exe`, or use `install.bat` for per-user installation.

### Uninstall and upgrades

Use Windows **Installed apps → TrafficMonitorPlus → Uninstall** for the Setup version. The installer upgrades the same installation directory. Exit the running app before manually replacing portable files. User settings and history are retained in `%LOCALAPPDATA%\TrafficMonitorPlus`; the installer does not replace them with another user's configuration.

## Features

- See live upload and download rates, CPU and GPU load and temperatures, and RAM usage. Auto Compact brings the upload and download arrows closer to their speed values and adds a small gap before CPU.
- Follow Windows taskbar auto-hide and recover the widget after Explorer rebuilds the taskbar, the computer wakes, or display scaling changes. Configure separate hiding for fullscreen apps. Choose another Explorer taskbar in **Performance & sensors** or use **Reset widget position** from the tray menu.
- Hover over CPU, GPU, or RAM to see the three processes using the most of that resource. The card shows CPU and GPU percentages or RAM in MB/GB. GPU usage matches the adapter shown in the taskbar.
- Hover over either network speed for today's download, upload, and combined totals. Daily per-app totals use Windows records when available and show **tracked since** when using locally tracked history.
- Open Quick Panel with a click or `Win + Shift + M`. Filter the Overview by activity, network, or CPU and RAM. Pin the panel to keep it open or press `Esc` to close it.
- In Processes, sort by CPU, GPU, or memory and see process IDs. Close eligible apps after confirmation. In Storage, check drive capacity and free space or click to open a drive.
- Use **Performance & sensors** to pick a Wi-Fi, Ethernet or cellular adapter and optionally reduce background polling on battery.
- Customize the layout, position, labels, units, colors, alerts, and Windows startup. Preview widget changes in Settings before applying them.
- Hover over a CPU or GPU temperature reading to see the taskbar reading, latest sample, and 30-second peak. Some sensors and live per-app traffic require administrator access, and sensor availability depends on the hardware. [Measurement details](docs/TELEMETRY_ACCURACY.md).

## Project origins and credits

TrafficMonitorPlus began with TrafficMonitor, and this repository preserves the upstream commit history. Version 2 introduced a redesigned taskbar interface, process hover cards, and Quick Panel. The project uses TrafficMonitor's `OpenHardwareMonitorApi` bridge components and references its Windows GPU Engine counter implementation. Upstream credits and license details are recorded in [Third-party notices](THIRD_PARTY_NOTICES.md), [COPYRIGHT.md](COPYRIGHT.md), and the [bundled licenses](licenses/).

Yashwant Mandal used **OpenAI Codex** and **Google Antigravity** as development tools for TrafficMonitorPlus.

| Workflow | TrafficMonitor | TrafficMonitorPlus 2.0.7 |
| --- | --- | --- |
| Monitor at a glance | Floating window or taskbar display, with live network and system readings | Compact taskbar display with live upload, download, CPU, GPU, and memory readings |
| See today's data use | Today's traffic totals and historical statistics | Hover over either network speed for a card with today's download, upload, and combined totals |
| Investigate resource use | System readings in the floating window or on the taskbar | Hover over CPU, GPU, or RAM for the top three processes. Click the taskbar monitor to open Quick Panel for per-app activity, sortable processes, and storage |

The comparison covers selected workflows in the main applications. See the original project's [feature list](https://github.com/zhongyang219/TrafficMonitor/blob/master/README_en-us.md#main-features) and [changelog](https://github.com/zhongyang219/TrafficMonitor/blob/master/UpdateLog/update_log_en-us.md) for its other capabilities, including skins and plugin support.

## Screenshots

### Taskbar monitor

Live network speed and hardware readings beside the Windows notification area.

![Taskbar monitor showing upload and download speeds, CPU and GPU readings, and RAM usage](docs/screenshots/taskbar-monitor.png)

### Top RAM processes hover card

Hover over RAM to see the three processes using the most memory. CPU and GPU have their own usage cards.

![Taskbar RAM hover card showing the three processes using the most memory](docs/screenshots/ram-process-hover.png)

### Daily data usage hover card

Hover over either network speed to see today's downloaded, uploaded, and combined data.

![Daily data usage hover card showing download, upload, and combined totals](docs/screenshots/daily-data-usage-hover.png)

### Quick Panel Processes

Sort processes by CPU, GPU, or memory. The screenshot shows the memory view with process IDs, usage, and close controls.

![Quick Panel Processes tab sorted by memory usage](docs/screenshots/quick-panel-processes.png)

### Taskbar display menu

Right-click the monitor to toggle individual readings, open Settings, or exit.

![Taskbar context menu with checkmarks for enabled readings](docs/screenshots/taskbar-display-menu.png)

### Settings overview

Preview the widget and check current readings, startup, and fullscreen behavior. Use the sidebar to adjust more options.

![Settings overview showing the widget preview, daily data, CPU temperature, and quick settings](docs/screenshots/settings-overview-clear.png)

## Build from source

Install Visual Studio 2022 **Desktop development with C++**, CMake and a Windows SDK. Build x64:

```powershell
cmake -S . -B out -A x64 -DBUILD_TESTING=ON
cmake --build out --config Release --parallel 4
ctest --test-dir out -C Release --output-on-failure
```

To build both the Setup EXE and portable ZIP, install Inno Setup 6 and run `./scripts/package-release.ps1`. This verifies the bundled Microsoft runtime signature and writes release packages plus `SHA256SUMS.txt` to `dist`.

GitHub Actions builds on `windows-2022`, runs automated tests, and smoke-tests installation and uninstallation before uploading tagged release assets. Run the `desktop`-labelled compositor and taskbar tests in an interactive Windows session.

## Validation and licensing

The taskbar, layout, and rendering regression tests were run on Windows 11 x64. Windows 10 runtime validation remains pending. Regular sign-in startup uses the current user account. For advanced sensors, choose **Restart as administrator for sensors** in Settings. [Release validation checklist](RELEASE_VALIDATION.md).

[Project license](LICENSE) · [Copyright notice](COPYRIGHT.md) · [Third-party notices](THIRD_PARTY_NOTICES.md) · [Bundled dependency licenses](licenses/).

Version 2 replaces the older public 1.x implementation. Previous Git history and earlier releases are retained.

## Support

TrafficMonitorPlus is free to download. GitHub sponsorships are not open yet. If you use the app, you can support it by starring the repository, sharing the demo, or [reporting an issue](https://github.com/yashwantmandal26/TrafficMonitorPlus/issues).

## Author & Copyright

Developed and maintained by **Yashwant Mandal**.  
`Copyright © 2026 Yashwant Mandal` — see [COPYRIGHT.md](COPYRIGHT.md) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
