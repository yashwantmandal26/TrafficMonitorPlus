#pragma once
#include <map>
#include <string>
#include <vector>
#include <cmath>
#include <algorithm>
#include <cwchar>
#include <format>
#include <string_view>

namespace tmp {
enum class GpuAdapterType { Unknown, Integrated, Discrete };

inline std::wstring GpuAdapterKey(std::wstring_view engine) {
    unsigned high = 0, low = 0;
    const std::wstring text(engine);
    if (std::swscanf(text.c_str(), L"luid_0x%x_0x%x", &high, &low) != 2) return {};
    return std::format(L"luid_0x{:08x}_0x{:08x}", high, low);
}

inline bool StartsWithCaseInsensitive(std::wstring_view text, std::wstring_view prefix) {
    if (text.size() < prefix.size()) return false;
    for (size_t i = 0; i < prefix.size(); ++i) {
        wchar_t a = text[i], b = prefix[i];
        if (a >= L'a' && a <= L'z') a = static_cast<wchar_t>(a - (L'a' - L'A'));
        if (b >= L'a' && b <= L'z') b = static_cast<wchar_t>(b - (L'a' - L'A'));
        if (a != b) return false;
    }
    return true;
}

inline bool IsPciDisplayInstance(std::wstring_view instance_id) {
    return StartsWithCaseInsensitive(instance_id, L"PCI\\VEN_");
}

inline bool IsNvidiaPciInstance(std::wstring_view instance_id) {
    return StartsWithCaseInsensitive(instance_id, L"PCI\\VEN_10DE");
}

inline bool HasDedicatedGpu(const std::map<std::wstring, GpuAdapterType>& adapter_types) {
    return std::any_of(adapter_types.begin(), adapter_types.end(),
        [](const auto& entry) { return entry.second == GpuAdapterType::Discrete; });
}

inline bool HasDedicatedGpu(
    const std::map<std::wstring, GpuAdapterType>& adapter_types,
    const std::vector<std::wstring>& disabled_pci_display_instances) {
    if (HasDedicatedGpu(adapter_types)) return true;
    const bool has_active_igpu = std::any_of(adapter_types.begin(), adapter_types.end(),
        [](const auto& entry) { return entry.second == GpuAdapterType::Integrated; });
    for (const auto& instance_id : disabled_pci_display_instances) {
        if (IsNvidiaPciInstance(instance_id)) return true;
        if (has_active_igpu && IsPciDisplayInstance(instance_id)) return true;
    }
    return false;
}

inline std::wstring SelectGpuPrefix(
    const std::wstring& engine,
    const std::map<std::wstring, GpuAdapterType>& adapter_types,
    bool has_dedicated_gpu) {
    if (!has_dedicated_gpu) return L"GPU:";
    const auto key = GpuAdapterKey(engine);
    if (key.empty()) return L"GPU:";
    const auto found = adapter_types.find(key);
    if (found == adapter_types.end()) return L"GPU:";
    switch (found->second) {
        case GpuAdapterType::Integrated: return L"iGPU:";
        case GpuAdapterType::Discrete:   return L"dGPU:";
        default:                         return L"GPU:";
    }
}

// Sum process contexts belonging to the same physical engine, then select
// the busiest engine. Distinct GPUs/engines must not be added together.
inline double AggregateGpuEngines(const std::vector<std::pair<std::wstring, double>>& samples,
    const std::map<std::wstring, unsigned>& hardware_adapters,
    std::wstring* selected_engine = nullptr, const std::wstring& preferred_engine = {}) {
    std::map<std::wstring, double> engines;
    std::map<std::wstring,double> unique_samples;
    for (const auto& [name, value] : samples) {
        const auto luid = name.find(L"luid_");
        const auto engine = name.find(L"_eng_", luid);
        const auto type = name.find(L"_engtype_", engine);
        if (luid == std::wstring::npos || engine == std::wstring::npos ||
            type == std::wstring::npos || !std::isfinite(value) || value < 0) continue;
        auto [it,added]=unique_samples.emplace(name,value);
        if(!added)it->second=(std::max)(it->second,value);
    }
    for(const auto& [name,value]:unique_samples){
        const auto luid=name.find(L"luid_");
        const auto type=name.find(L"_engtype_",name.find(L"_eng_",luid));
        engines[name.substr(luid,type-luid)]+=value;
    }
    if (selected_engine) selected_engine->clear();
    double busiest = -1;
    for (const auto& [engine, value] : engines) {
        // PDH includes software renderers and stale, disconnected adapters.
        if (!hardware_adapters.contains(GpuAdapterKey(engine))) continue;
        if (value > busiest || (value == busiest && engine == preferred_engine)) {
            busiest = value;
            if (selected_engine) *selected_engine = engine;
        }
    }
    if (busiest < 0.0) return -1.0;
    return std::clamp(busiest, 0.0, 100.0);
}

// Aggregate per-PID GPU utilization on hardware adapters (busiest physical engine per PID).
inline std::map<unsigned long, double> AggregateProcessGpuUsage(
    const std::vector<std::pair<std::wstring, double>>& samples,
    const std::map<std::wstring, unsigned>& hardware_adapters,
    const std::wstring& active_adapter = {},
    std::map<unsigned long, double>* active_adapter_usage = nullptr) {
    std::map<std::wstring, double> unique_samples;
    for (const auto& [name, value] : samples) {
        if (!name.starts_with(L"pid_")) continue;
        const auto luid = name.find(L"_luid_");
        const auto engine = name.find(L"_eng_", luid);
        const auto type = name.find(L"_engtype_", engine);
        if (luid == std::wstring::npos || engine == std::wstring::npos ||
            type == std::wstring::npos || !std::isfinite(value) || value < 0.0) continue;
        if (!hardware_adapters.contains(GpuAdapterKey(name.substr(luid + 1)))) continue;
        auto [it, added] = unique_samples.emplace(name, value);
        if (!added) it->second = (std::max)(it->second, value);
    }

    std::map<std::pair<unsigned long, std::wstring>, double> per_pid_engine;
    for (const auto& [name, value] : unique_samples) {
        const auto luid = name.find(L"_luid_");
        if (luid == std::wstring::npos || luid <= 4) continue;
        unsigned long pid = 0;
        if (std::swscanf(name.c_str(), L"pid_%lu_", &pid) != 1 || pid == 0 || pid == 4) continue;
        const auto type = name.find(L"_engtype_", luid);
        if (type == std::wstring::npos) continue;
        const std::wstring engine = name.substr(luid + 1, type - (luid + 1));
        per_pid_engine[{pid, engine}] += value;
    }

    std::map<unsigned long, double> result;
    if (active_adapter_usage) active_adapter_usage->clear();
    for (const auto& [key, value] : per_pid_engine) {
        const double clamped = std::clamp(value, 0.0, 100.0);
        auto [it, added] = result.emplace(key.first, clamped);
        if (!added) it->second = (std::max)(it->second, clamped);
        if (active_adapter_usage && GpuAdapterKey(key.second) == active_adapter) {
            auto& usage = (*active_adapter_usage)[key.first];
            usage = (std::max)(usage, clamped);
        }
    }
    return result;
}
}
