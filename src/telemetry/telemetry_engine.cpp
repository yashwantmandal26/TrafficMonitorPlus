// TrafficMonitorPlus - Telemetry Engine Implementation
#include "pch.h"
#include "telemetry/telemetry_engine.h"

namespace tmp {

TelemetryEngine::TelemetryEngine()
    : m_network()
{
}

void TelemetryEngine::Init() {
    m_network.SetAdapterFilter(m_requested_adapter);
    m_network.Init();
    m_cpu.Init();
    m_memory.Poll();
    m_battery.Init();
    m_hardware.Init();
}

void TelemetryEngine::StartPolling() {
    if (m_poll_worker.joinable()) return;
    m_poll_worker = std::jthread([this](std::stop_token stop) {
        while (!stop.stop_requested()) {
            Poll();
            std::unique_lock lock(m_mutex);
            const int interval = m_interval_ms;
            const auto adapter = m_requested_adapter;
            m_poll_changed.wait_for(lock, stop, std::chrono::milliseconds(interval), [&] {
                return m_interval_ms != interval || m_requested_adapter != adapter;
            });
        }
    });
}

void TelemetryEngine::StopPolling() {
    if (!m_poll_worker.joinable()) return;
    m_poll_worker.request_stop();
    m_poll_worker.join();
}

void TelemetryEngine::SetPollInterval(int milliseconds) {
    m_hardware.SetInterval(milliseconds);
    {
        std::lock_guard lock(m_mutex);
        m_interval_ms = milliseconds;
    }
    m_poll_changed.notify_all();
}

void TelemetryEngine::Poll() {
    {
        std::lock_guard lock(m_mutex);
        m_network.SetAdapterFilter(m_requested_adapter);
    }
    m_network.Poll();
    m_cpu.Poll();
    m_memory.Poll();
    m_battery.Poll();
    m_hardware.Poll();

    std::lock_guard<std::mutex> lock(m_mutex);

    m_latest.download_bytes_per_sec = m_network.GetDownloadBytesPerSec();
    m_latest.upload_bytes_per_sec   = m_network.GetUploadBytesPerSec();
    m_latest.total_session_download = m_network.GetTotalDownloadedBytes();
    m_latest.total_session_upload   = m_network.GetTotalUploadedBytes();

    m_latest.cpu_usage_percent = m_cpu.GetUsagePercent();
    m_latest.cpu_freq_ghz      = m_cpu.GetFrequencyGHz();

    m_latest.ram_usage_percent = m_memory.GetUsagePercent();
    m_latest.ram_used_bytes    = m_memory.GetUsedBytes();
    m_latest.ram_total_bytes   = m_memory.GetTotalBytes();

    // Hardware sensors (OpenHardwareMonitor or NVAPI)
    const auto hardware = m_hardware.GetReadout();
    m_latest.cpu_temp_celsius=hardware.cpu_temperature;
    m_latest.gpu_usage_percent=hardware.gpu_usage;
    m_latest.gpu_temp_celsius=hardware.gpu_temperature;
    m_latest.gpu_prefix        = hardware.gpu_prefix;
    if (hardware.gpu_inventory_ready) {
        m_latest.has_dedicated_gpu = hardware.has_dedicated_gpu;
    }
    m_latest.cpu_temperature_summary = hardware.cpu_temperature_summary;
    m_latest.gpu_temperature_summary = hardware.gpu_temperature_summary;

    // Battery
    m_network_ip = m_network.GetLocalIP();
    m_network_name = m_network.GetAdapterName();
    m_latest.has_battery = m_battery.HasBattery();
    m_latest.battery_wattage   = m_battery.GetWattage();
    m_latest.battery_percent   = m_battery.GetBatteryPercent();

    // Network ping & quality

    // Display

    m_latest.timestamp = std::chrono::steady_clock::now();
}

TelemetryData TelemetryEngine::GetLatestData() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_latest;
}

void TelemetryEngine::SetAdapterFilter(const std::wstring& name) {
    {
        std::lock_guard lock(m_mutex);
        m_requested_adapter = name;
    }
    m_poll_changed.notify_all();
}

std::wstring TelemetryEngine::GetLocalIP() const {
    std::lock_guard lock(m_mutex);
    return m_network_ip;
}

std::wstring TelemetryEngine::GetAdapterName() const {
    std::lock_guard lock(m_mutex);
    return m_network_name;
}

std::vector<NetworkAdapterOption> TelemetryEngine::GetAvailableAdapters() const {
    return m_network.GetAvailableAdapters();
}

} // namespace tmp
