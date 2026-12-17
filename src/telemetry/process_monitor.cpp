// TrafficMonitorPlus - Process Monitor Implementation
#include "pch.h"
#include "telemetry/process_monitor.h"
#include "telemetry/system_process_guard.h"

namespace tmp {

static uint64_t FileTimeToUInt64(const FILETIME& ft) {
    ULARGE_INTEGER uli{};
    uli.LowPart  = ft.dwLowDateTime;
    uli.HighPart = ft.dwHighDateTime;
    return uli.QuadPart;
}

bool CompareProcessCpuUsage(const ProcessInfo& a, const ProcessInfo& b) noexcept {
    if (a.cpu_percent != b.cpu_percent) {
        return a.cpu_percent > b.cpu_percent;
    }
    if (a.memory_bytes != b.memory_bytes) {
        return a.memory_bytes > b.memory_bytes;
    }
    return a.pid < b.pid;
}

ProcessMonitor::ProcessMonitor(std::function<std::vector<ProcessInfo>()> sampler)
    : m_sampler(std::move(sampler)) {
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    m_num_processors = (std::max)(1UL, GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));
    m_last_poll = std::chrono::steady_clock::now() - std::chrono::milliseconds(1500);
}

ProcessMonitor::~ProcessMonitor() {
    // The worker owns access to CPU history until it finishes. Join before any
    // members it uses are destroyed; it never waits on the window thread.
    if (m_worker.valid()) m_worker.wait();
}

void ProcessMonitor::Poll(bool request_sample) {
    // Called on the UI thread: publish only completed, immutable snapshots.
    if (m_worker.valid()) {
        if (m_worker.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
        try {
            m_all_processes = m_worker.get();
            m_processes.clear();
            std::copy_if(m_all_processes.begin(), m_all_processes.end(), std::back_inserter(m_processes),
                [](const ProcessInfo& process) { return process.show_in_dashboard; });
            m_top_cpu.assign(m_processes.begin(), m_processes.begin() + (std::min)(size_t{6}, m_processes.size()));
        } catch (...) { /* Keep the last successful snapshot. */ }
    }
    if (!request_sample) return;
    auto now = std::chrono::steady_clock::now();
    auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - m_last_poll).count();
    if (elapsed_ms < 1500) {
        return; // Throttle process snapshot to every 1.5 seconds to minimize CPU usage
    }
    m_last_poll = now;
    try {
        m_worker = std::async(std::launch::async, [this]() {
            auto processes = m_sampler ? m_sampler() : SampleProcesses();
            std::sort(processes.begin(), processes.end(), CompareProcessCpuUsage);
            return processes;
        });
    } catch (...) { /* Retry on the next sampling interval. */ }
}

std::vector<ProcessInfo> ProcessMonitor::SampleProcesses() {
    HANDLE hSnapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnapshot == INVALID_HANDLE_VALUE) {
        throw std::runtime_error("Process snapshot failed");
    }

    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);

    std::vector<ProcessInfo> current_list;
    std::set<DWORD> active_pids;

    if (Process32FirstW(hSnapshot, &pe)) {
        do {
            if (pe.th32ProcessID == 0 || pe.th32ProcessID == 4) {
                continue; // Skip Idle and System
            }

            active_pids.insert(pe.th32ProcessID);

            ProcessInfo process{};
            process.pid = pe.th32ProcessID;
            process.name = pe.szExeFile;
            process.show_in_dashboard = false;
            HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process.pid);
            if (handle) {
                FILETIME created{}, exited{}, kernel{}, user{};
                bool has_cpu_sample = false;
                if (GetProcessTimes(handle, &created, &exited, &kernel, &user)) {
                    process.created = FileTimeToUInt64(created);
                    const auto now = std::chrono::steady_clock::now();
                    const auto previous = m_history.find(process.pid);
                    if (previous != m_history.end() && CompareFileTime(&previous->second.created, &created) == 0) {
                        const auto old_time = FileTimeToUInt64(previous->second.last_kernel) +
                                              FileTimeToUInt64(previous->second.last_user);
                        const auto new_time = FileTimeToUInt64(kernel) + FileTimeToUInt64(user);
                        const double elapsed_ms = std::chrono::duration<double, std::milli>(now - previous->second.last_time).count();
                        if (elapsed_ms > 0 && new_time >= old_time) {
                            process.cpu_percent = std::clamp(
                                static_cast<double>(new_time - old_time) / (elapsed_ms * 100.0 * m_num_processors),
                                0.0, 100.0);
                            has_cpu_sample = true;
                        }
                    }
                    m_history[process.pid] = {created, kernel, user, now};
                }

                PROCESS_MEMORY_COUNTERS counters{};
                if (K32GetProcessMemoryInfo(handle, &counters, sizeof(counters))) {
                    process.memory_bytes = counters.WorkingSetSize;
                }
                process.show_in_dashboard = process.cpu_percent > 0.1 ||
                    process.memory_bytes > (has_cpu_sample ? 15u : 20u) * 1024u * 1024u;
                if (process.show_in_dashboard) {
                    wchar_t exe_path[1024]{};
                    DWORD exe_len = _countof(exe_path);
                    const std::wstring_view path_view = QueryFullProcessImageNameW(handle, 0, exe_path, &exe_len)
                        ? std::wstring_view(exe_path, exe_len) : std::wstring_view{};
                    process.is_system = IsSystemCriticalProcess(process.name, path_view, false);
                }
                CloseHandle(handle);
            }
            current_list.push_back(std::move(process));
        } while (Process32NextW(hSnapshot, &pe));
    }

    CloseHandle(hSnapshot);

    // Clean up dead PIDs from history
    for (auto it = m_history.begin(); it != m_history.end(); ) {
        if (!active_pids.contains(it->first)) {
            it = m_history.erase(it);
        } else {
            ++it;
        }
    }

    return current_list;
}

} // namespace tmp
