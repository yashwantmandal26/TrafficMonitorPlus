# TrafficMonitorPlus

See what your Windows PC is doing without leaving the taskbar. TrafficMonitorPlus shows live upload and download speeds, CPU and GPU usage and temperatures, and memory usage. Hover for context or open **Quick Panel** to see which apps and processes are active.

[Download Setup EXE](https://github.com/yashwantmandal26/TrafficMonitorPlus/releases/download/v2.0.8/TrafficMonitorPlus-2.0.8-Setup-x64.exe) · [Portable ZIP](https://github.com/yashwantmandal26/TrafficMonitorPlus/releases/download/v2.0.8/TrafficMonitorPlus-2.0.8-windows-x64.zip) · [Latest release](https://github.com/yashwantmandal26/TrafficMonitorPlus/releases/latest) · [Install from a terminal](#terminal-install)

[![Sponsor TrafficMonitorPlus](https://img.shields.io/badge/Sponsor-TrafficMonitorPlus-EA4AAA?logo=githubsponsors&logoColor=white)](#support)

![TrafficMonitorPlus demo showing live taskbar readings, the top RAM processes, today's network totals, and the display menu](docs/screenshots/trafficmonitorplus-demo.gif)

## From a reading to an answer

| When you want to know… | What to do |
| --- | --- |
| **Is my PC sending or receiving data?** | Check the live upload and download rates. The readings change color with traffic intensity. Hover over either speed for today's download, upload, and combined totals. |
| **Which apps are using the network?** | Click the taskbar monitor or press `Win + Shift + M` to open **Quick Panel**. Its network view shows activity by app. |
| **What's using my CPU, GPU, or memory?** | Hover over the reading for the three processes using the most of that resource. Open **Processes** in Quick Panel to sort the full list. |
| **What can I do about a process?** | Use the close control in Quick Panel to force-close an eligible app after confirming. Protected Windows processes are blocked. |
| **How hot is my hardware, or how much drive space is left?** | Hover over a CPU or GPU temperature reading for the current value, latest sample, and 30-second peak. Open **Storage** in Quick Panel to check drive capacity and free space. |

An unexpected upload can be a routine sync or a background app. The taskbar helps you notice it, and Quick Panel gives you a place to investigate.

## Download and install

**Windows 10 version 1809 or later, or Windows 11, x64.** The installer is unsigned. Some sensors and live per-app traffic require administrator access. Sensor availability depends on the hardware and drivers. [Measurement details](docs/TELEMETRY_ACCURACY.md)

- **Setup EXE** is the simplest option for a first install or upgrade. Open the installer and follow the setup wizard. The Microsoft Visual C++ runtime is bundled. Setup also offers PawnIO for advanced temperature readings.
- **Portable ZIP** keeps the app in a folder of your choice. Extract the whole archive before running `TrafficMonitorPlus.exe`. If the Microsoft Visual C++ x64 runtime is missing, run the signed runtime installer in `prerequisites` first.

[Latest release and checksums](https://github.com/yashwantmandal26/TrafficMonitorPlus/releases/latest)

### Terminal install

Paste the command for your shell. It downloads the latest stable Windows installer, verifies its SHA-256 checksum against the release manifest, and opens the setup wizard. Approve the Windows administrator prompt if shown.

**PowerShell**

```powershell
& ([ScriptBlock]::Create((Invoke-RestMethod -UseBasicParsing 'https://raw.githubusercontent.com/yashwantmandal26/TrafficMonitorPlus/master/scripts/web-install.ps1'))) -Interactive
```

**Command Prompt (CMD)**

```cmd
powershell.exe -NoProfile -Command "& ([ScriptBlock]::Create((Invoke-RestMethod -UseBasicParsing 'https://raw.githubusercontent.com/yashwantmandal26/TrafficMonitorPlus/master/scripts/web-install.ps1'))) -Interactive"
```

[Read the installer script](scripts/web-install.ps1) before running it. To download and verify the installer without opening Setup, replace `-Interactive` with `-VerifyOnly`.

### First run and upgrades

Launch **TrafficMonitorPlus** from the Start menu. Click the widget to open Quick Panel or right-click it to choose readings, open Settings, or exit. The Setup EXE upgrades the existing install. For the portable version, exit the app before replacing its files. To remove the installed version, open **Settings → Apps → Installed apps** in Windows. User settings and history are stored in `%LOCALAPPDATA%\TrafficMonitorPlus`.

## Customize the taskbar

- Choose the readings, position, spacing, labels, units, colors, and alerts you want. Preview changes in Settings before applying them.
- Pin Quick Panel when you need to keep it visible. Its Overview can focus on network activity or CPU and memory.
- Choose a network adapter or taskbar, reduce background polling on battery, and control when the widget hides. It follows taskbar auto-hide and restores after Explorer restarts, sleep, or a display scaling change.
- Daily per-app totals use Windows records when available. When the app falls back to its own history, **tracked since** shows where that history begins.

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

## Project origins and credits

TrafficMonitorPlus is developed and maintained by **Yashwant Mandal**. It grew out of [TrafficMonitor by zhongyang219 and its contributors](https://github.com/zhongyang219/TrafficMonitor), and the repository preserves the upstream commit history. The original project provides taskbar readings, traffic history, skins, and plugins. For TrafficMonitorPlus v2, I redesigned the taskbar interface and built the process hover cards and Quick Panel so users could follow a reading through to the app behind it.

TrafficMonitorPlus uses TrafficMonitor's `OpenHardwareMonitorApi` bridge components and references its Windows GPU Engine counter implementation. I used **OpenAI Codex** and **Google Antigravity** during development.

[Project license](LICENSE) · [Copyright notice](COPYRIGHT.md) · [Third-party notices](THIRD_PARTY_NOTICES.md) · [Bundled dependency licenses](licenses/)

## Validation

Taskbar, layout, and rendering regression tests were run on Windows 11 x64. Windows 10 runtime validation remains pending. See the [release validation checklist](RELEASE_VALIDATION.md).

## Support

If you find an issue or have an idea for Quick Panel, [open an issue](https://github.com/yashwantmandal26/TrafficMonitorPlus/issues) and include your Windows version and what you were trying to do. If the project is useful to you, you can star the repo or share the demo.

GitHub sponsorships are not open yet.
