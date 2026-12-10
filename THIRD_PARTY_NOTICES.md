# Sensor references and dependencies

TrafficMonitor by zhongyang219 is the implementation reference for the LibreHardwareMonitor bridge and Windows GPU Engine performance counters:
https://github.com/zhongyang219/TrafficMonitor
Inspected commit: 930f17533d6098989ebad62f210aa97d75ef174b.
The existing OpenHardwareMonitorApi DLL, import library and headers expose this project's bridge API. Its license and copyright notice are preserved in licenses/TrafficMonitor-LICENSE.txt. The GPU counter aggregator here groups by physical adapter and engine rather than combining different GPUs.

LibreHardwareMonitorLib.dll (0.9.6.0, win-x64 net472) provides hardware sensor access via the PawnIO backend instead of WinRing0. Project: https://github.com/LibreHardwareMonitor/LibreHardwareMonitor. MPL 2.0 text is in licenses/LibreHardwareMonitor-LICENSE.txt. Bundled MPL 2.0 dependencies: BlackSharp.Core 1.0.7, DiskInfoToolkit 1.1.2, RAMSPDToolkit-NDD 1.4.2; bundled MIT Microsoft runtime packages: System.Buffers, System.Memory, System.Numerics.Vectors, System.Runtime.CompilerServices.Unsafe, System.Threading.AccessControl.

HidSharp.dll 2.6.4 by James F. Bellinger is a required managed dependency of LibreHardwareMonitorLib. License: licenses/HidSharp-LICENSE.txt. Package: https://www.nuget.org/packages/HidSharp/2.6.4.

PawnIO (PawnIO_setup.exe 2.2.0 by namazso, https://pawnio.eu / https://github.com/namazso/PawnIO.Setup) is the signed kernel driver bundled in installer prerequisites for CPU temperature and MSR sensor access without WinRing0. Licensed under GPL-2.0 with the PawnIO module/IOCTL exception. Sensors depend on driver and administrator support; no Windows Defender or security settings are modified by this app.
