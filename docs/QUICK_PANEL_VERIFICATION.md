# Quick Panel — fixed layout and live network verification

Verified on 19 November 2026.

## Corrected behavior

- **Quick Panel** uses one 480 × 632 DIP frame. Tabs, All/Data/System filters, empty/failed states, process/drive pages, and confirmation dialogs do not resize or move it. The footer stays at the same coordinates. Monitor DPI/work-area fitting applies when opening the panel.
- Upload and download cards now rank **live per-app bytes/second**, rather than delayed Windows daily records. A private real-time Windows ETW session captures TCP and UDP transfers for IPv4 and IPv6. This includes UDP traffic used by modern browsers. Loopback is excluded in production.
- Events use the network event payload's process ID. Connect, retransmit and copy events are excluded to prevent double counting. Process executable names are resolved without treating generic process disk I/O as network traffic. Shared service hosts remain identified as hosts; the collector does not invent an individual service identity.
- Capture continues while the panel is hidden. Daily app totals save every 30 seconds and on normal exit, survive restarts, and reset at local midnight using event timestamps. Missing earlier traffic is not invented. When Windows daily records are absent, the panel explicitly labels the fallback **tracked since HH:MM**.
- Adapter history charts fill inactive upload/download cards. Daily empty states distinguish measured adapter session traffic from unavailable earlier app attribution.
- A delayed Windows zero no longer hides bytes already measured by the adapter tracker in the tooltip, Settings or Data usage dialog. Whole data sources are selected without adding overlapping native/tracked counters.
- The taskbar usage tooltip is suppressed while Quick Panel is open, including tooltip recreation, so it cannot cover the action buttons.
- Existing safe process close, sort, pagination, pin, keyboard and asynchronous storage behavior remains covered by regression tests.

## Validation

**Release build succeeded; all 19 CTest checks passed (43.81 seconds).** This includes the previously failing layered-rendering check, fixed physical panel bounds across options, fixed footer positions, navigation, process identity protection, sorting, storage actions, network decoder/rates, zero-on-idle, midnight rollover, persistence, and delayed-native-total fallback.

An elevated live integration test sent and received **600,000 bytes** through owned local UDP sockets. ETW captured **600,000 upload and 600,000 download bytes** under the correct test executable, with non-zero live rates and **zero lost events**. This controlled fixture explicitly includes loopback; production capture excludes it.

A separate elevated probe with production loopback filtering observed actual **brave.exe** traffic, including approximately **3.14 MB/s download and 27.1 KB/s upload** in one sample, and positive traffic for other running applications. It reported zero lost events. Rates naturally vary as browsers buffer and connections become idle.

Visual checks used the explicitly labelled development fixture for live upload/download cards, System Hogs and Storage. The frame and footer remained fixed. Synthetic fixture readings are never used by the production app.

## Windows API references

- [Private system logger configuration](https://learn.microsoft.com/en-us/windows/win32/etw/configuring-and-starting-a-systemtraceprovider-session)
- [TCP/IP event types and process attribution](https://learn.microsoft.com/en-us/windows/win32/etw/tcpip)
- [TCP IPv4 transfer payload](https://learn.microsoft.com/en-us/windows/win32/etw/tcpip-sendipv4)
- [UDP IPv4 transfer payload](https://learn.microsoft.com/en-us/windows/win32/etw/udpip-typegroup1)
- [UDP IPv6 transfer payload](https://learn.microsoft.com/en-us/windows/win32/etw/udpip-typegroup2)

The session is owned and stopped by this app; it does not attach to or stop other applications' trace sessions. Capture failure, permission failure and event loss are surfaced in Quick Panel.

Build artifact: `out-live/Release/TrafficMonitorPlus.exe`. The root executable and the earlier `out/Release` executable are synchronized by the verified restart helper, which preserves a backup of the previous root executable.

## Running production build confirmed

The corrected root executable was launched successfully as PID 14492. The root executable and the earlier `out/Release` copy were updated from the tested `out-live/Release` build. Verified build SHA-256: `6F76E1FA257BB3BD9A70C6EB65F90D4612F5A5BE4D48B07616F2C169D0D17C47`.

The running production app subsequently persisted real captured traffic for 8 apps. One saved sample contained **brave.exe: 14,711,965 download bytes and 334,998 upload bytes**, with tracking coverage starting at **02:08 IST**. This confirms the app's actual capture-to-UI/history data path, beyond the standalone fixture/probe.
