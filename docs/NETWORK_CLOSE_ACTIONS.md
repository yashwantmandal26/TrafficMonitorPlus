# Closing active network apps and services

20 November 2026

Uploading now and Downloading now rows now include a close cross. Names and speeds leave space for the button. The fixed panel size, clipped hit regions, scrollbar and existing navigation are preserved.

The live collector supplies active process IDs and creation times with each executable group. On click, the app verifies the sampled identity and freezes the exact current process group for confirmation. Browser workers with the same executable path are included; the confirmation reports the process count. Executable paths and process creation times are checked again before termination. Historical, unresolved and exited identities cannot be used to close a different process. Cancellation and stale-PID rejection were tested.

For running Windows services, the click resolves actual Service Control Manager identities for the sampled process IDs. A service picker allows one specific service to be selected, followed by a separate Stop service confirmation. The shared host itself is not terminated from these network rows. Before sending the stop request, the service PID and executable creation time are revalidated. Access-denied and stop failures are reported rather than presented as success.

Tests use two child processes created by dashboard_tests. Both network directions expose close buttons, cancel leaves both children running, and confirming the download-row cross closes both child instances and reports only successful callbacks. Service picker isolation and service PID mismatch rejection are checked without stopping a real Windows service. The existing live TCP/UDP measurement and persistence tests pass.

API references: [service process identity](https://learn.microsoft.com/en-us/windows/win32/api/winsvc/ns-winsvc-service_status_process), [QueryServiceStatusEx](https://learn.microsoft.com/en-us/windows/win32/api/winsvc/nf-winsvc-queryservicestatusex).

Final verification: Release build and new network-close interaction tests passed. Full CTest result: **18/19 passed**; the separate taskbar/fullscreen interaction fixture failed its external fullscreen visibility checks. The shared renderer check passed in this run. No actual user app or Windows service was closed for testing.

Build SHA-256: `06BA06CADFF6D56692210FFA8B63EF371B901552DA9E58012B92F94A3CB1493F`.
