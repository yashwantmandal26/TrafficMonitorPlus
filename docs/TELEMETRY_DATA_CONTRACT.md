# Yash Traffic Monitor Pro - Telemetry Data Contract & Architecture Note

## 1. Purpose & Scope
This document defines the data contracts, timing models, scopes, and failure semantics for all network telemetry and historical usage tracking in **Yash Traffic Monitor Pro / TrafficMonitorPlus**.

The application consumes three distinct data sources that serve different operational purposes and possess different lifecycles. **These sources must never be silently treated as interchangeable or mixed without explicit UI distinction.**

---

## 2. Telemetry Sources Overview

| Characteristic | Selected-Adapter Live Throughput | App-Recorded History (`UsageHistory`) | Windows OS-Recorded History (WinRT / SRUM) |
| :--- | :--- | :--- | :--- |
| **Provider API** | Windows IP Helper (`GetIfTable2`, `MIB_IF_ROW2`) | In-memory accumulation + local JSON file | WinRT `NetworkInformation` & SRUM |
| **Scope** | Single selected network adapter (manual or auto-routed) | Active adapter while this application process is running | System-wide across all adapters/profiles 24/7 |
| **Freshness** | Instantaneous rate polled every tick (e.g. 500ms–5000ms) | Saved every 30s to `usage-history.json` | Updated by Windows kernel/service (~minutes/hourly) |
| **Uptime Dependency** | Real-time only (rates reset on startup or adapter change) | Requires application to be running to record bytes | Independent of app uptime; survives app restarts & reboots |
| **Attribution** | None (interface-level byte counters only) | None (total interface download/upload) | Process/App/Service level via SRUM attribution tags |
| **Failure Representation** | Negative rate (`-1.0 B/s`) when adapter down/query fails | Writable flag false; cached values preserved | Explicit status: `Loading`, `Complete`, `Partial`, `Failed`, `Stale` |

---

## 3. Detailed Data Contracts

### 3.1. Selected-Adapter Live Throughput (`NetworkMonitor`)
- **Query Mechanism**: Calls IP Helper `GetIfTable2`. Reads `InOctets` and `OutOctets` for the selected interface index/LUID.
- **Rate Calculation**:
  $$\text{Download Bps} = \frac{\text{InOctets}_{\text{now}} - \text{InOctets}_{\text{prev}}}{\Delta t}$$
  $$\text{Upload Bps} = \frac{\text{OutOctets}_{\text{now}} - \text{OutOctets}_{\text{prev}}}{\Delta t}$$
- **Adapter Selection Policy**:
  - **Auto Selection**: Selects the physical interface providing the active default IPv4 route (`GetBestRoute2`). If the default route shifts (e.g. Ethernet plugged in while on Wi-Fi), the active adapter changes automatically.
  - **Manual Selection**: Pinned to a user-chosen adapter identifier (Description / Alias / GUID). If the selected adapter disconnects or goes down (`OperStatus != IfOperStatusUp`):
    1. The monitor marks the adapter status as **Unavailable / Disconnected** (`m_adapter_connected = false`, rates reported as `-1.0`).
    2. The monitor **does not** silently switch to a fallback adapter.
    3. The monitor periodically checks for the preferred adapter's return. When it reconnects, monitoring resumes automatically.
- **Baseline Reset & Spike Prevention**:
  Whenever adapter selection switches, or an adapter reconnects after being down:
  - Counter baselines are re-established (`prev_bytes = current_row.Octets`).
  - No delta is calculated on that transition tick; rates are held at `0.0` or `-1.0`.
  - This prevents artificial multi-gigabyte throughput spikes caused by subtracting counters across disparate interfaces or across downtime.

### 3.2. App-Recorded Usage History (`UsageHistory`)
- **Storage**: `usage-history.json` in user app configuration directory.
- **Aggregation**: Accumulates cumulative byte deltas observed while Yash Monitor is executing.
- **Granularity**: Daily totals mapped by local date string `YYYY-MM-DD`. Monthly totals computed by aggregating days matching `YYYY-MM`.
- **Role**: Provides continuous fallback tracking when Windows SRUM is disabled, inaccessible, or on non-Windows 10/11 platforms.

### 3.3. Windows OS-Recorded History (WinRT `NetworkInformation` & SRUM)
- **API**: `Windows.Networking.Connectivity.NetworkInformation`.
- **Granularity**:
  - Summary: `GetNetworkUsageAsync` with granularity `DataUsageGranularity::Total`.
  - Detailed: Time-sliced intervals with total and per-app attribution (`GetAttributedNetworkUsageAsync`).
- **Network Scopes**:
  - **ActiveOnly**: Limits time-slice queries to network profiles currently connected (`NetworkConnectivityLevel != None`).
  - **AllNetworks**: Aggregates all connection profiles saved in the Windows profile cache, including disconnected Wi-Fi and VPN profiles.
- **Disconnected Profile Inclusion for Summaries**:
  When computing system-wide **Today** and **This Month** cumulative summaries, queries must encompass **all** profiles in the profile list regardless of current link state. A network disconnected at noon must retain its morning traffic in today's cumulative totals.
- **VPN / TAP Interface Accounting**:
  Packets routed through a virtual VPN/TAP adapter are typically recorded both on the virtual interface and on the underlying physical interface (Wi-Fi/Ethernet). When `AllNetworks` is queried, VPN traffic may appear duplicated across both profiles. This limitation is documented in UI notes and exported CSV headers.

---

## 4. Calendar Boundaries & Rollover Handling

- **Local Midnight Boundary**:
  - Start of "Today" is defined strictly as `00:00:00` in the user's current local timezone (`TzSpecificLocalTimeToSystemTime`).
  - Queries for "Today" span `[LocalMidnight(), now]`.
- **Month Boundary**:
  - Start of "This Month" is defined as day 1 of the current local calendar month at `00:00:00`.
  - Queries for "This Month" span `[MonthStart(), now]`.
- **Rollover & Cache Invalidation**:
  - When the date advances across local midnight (`current_date != snapshot.date`), the snapshot's "Today" value is immediately flagged as belonging to the previous day.
  - If a subsequent query fails or is delayed across midnight, the application **must not** display yesterday's cached total as today's total. It must either show the fresh day's total or display a clear stale/loading state.
- **Transactional Day/Month Updates**:
  - Queries for Today and This Month must commit transactionally. If one succeeds and the other encounters a provider exception, the results must record per-window validity (`today_valid`, `month_valid`) so that disparate time windows are never conflated.

---

## 5. Report Lifecycle & States

Every `NetworkUsageReport` generated by `WindowsNetworkUsage` must explicitly state its condition:

```
[ Loading ] ──> [ Complete ] (All time slices and attribution succeeded)
            ├──> [ Partial ]  (Some slices or attribution failed, partial data returned)
            ├──> [ Failed ]   (Query completely failed; no confirmed data)
            └──> [ Stale ]    (Cached prior report retained while refresh failed)
```

1. **`Loading`**: Query in progress; UI shows loading indicator. Export is locked.
2. **`Complete`**: All requested profile time slices and app attributions returned valid data.
3. **`Partial`**: One or more time slices or attribution queries failed. Tracked bytes reflect only successful slices. Failed slices are counted, and missing attribution is labeled `Attribution Unavailable (Query Error)`, **not** attributed to OS kernel overhead.
4. **`Failed`**: Provider threw an exception or returned no data. **Must never be displayed as confirmed 0 bytes.** UI displays an error notice.
5. **`Stale`**: A previously complete/partial report is retained for user inspection while a subsequent background refresh failed. Explicitly marked as stale with last update timestamp.

---

## 6. Attribution Integrity & Provider Error Separation

- When `GetAttributedNetworkUsageAsync` throws an exception or is unsupported:
  - The un-attributed bytes are **never** assigned to `__OS_UNATTRIBUTED__` ("System & Network Overhead").
  - They are attributed to `__ATTR_FAILED__` ("Attribution Unavailable (Provider Error)").
- Only when `GetAttributedNetworkUsageAsync` succeeds without exception, and the sum of attributed process bytes is strictly less than the total interface bytes for that slice, may the remainder be attributed to `__OS_UNATTRIBUTED__` (representing genuine kernel/NDIS driver/untagged traffic).

---

## 7. Export Integrity & CSV Format Contract

Detailed CSV exports (`WindowsNetworkUsage::ExportDetailedCsv`) must adhere to strict formatting standards:
1. **UTF-8 with BOM**: Begins with `\xEF\xBB\xBF` so that Microsoft Excel and Windows tools correctly parse Unicode characters (process names, localized dates, punctuation).
2. **Formula Injection Sanitization**:
   Any cell value whose first character is `=`, `+`, `-`, `@`, `\t` (0x09), or `\r` (0x0D) must be prepended with a single quote (`'`) to neutralize executable formula injection in spreadsheet applications.
3. **Quoting & Escaping**:
   Values containing commas, double quotes, newlines, or carriage returns must be wrapped in double quotes, with internal quotes escaped as `""`.
4. **Metadata Header**:
   Preceded by descriptive comment rows (`# ...`) documenting generation timestamp, selected time range, network scope, report status, completeness, and known limitations (e.g. VPN overlap).
5. **UI Binding**:
   The export button in the UI is bound strictly to the active, validated report. If the active report is not ready or failed, export is disabled or prompts the user. It never silently exports session history in place of detailed SRUM reports.
