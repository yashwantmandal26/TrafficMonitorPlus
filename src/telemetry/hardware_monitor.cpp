// TrafficMonitorPlus - Hardware Sensor Monitor Implementation
#include "pch.h"
#include "telemetry/hardware_monitor.h"
#include "telemetry/gpu_usage.h"
#include "telemetry/cpu_temperature.h"
#include "telemetry/measurement_validation.h"
#include <dxcore.h>
#include <dxgi1_2.h>
#include <setupapi.h>
#include <devguid.h>
#include <cfgmgr32.h>

namespace tmp {

namespace {
GpuAdapterType QueryGpuAdapterType(IDXCoreAdapterFactory* factory, const std::wstring& key) {
    if (!factory) return GpuAdapterType::Unknown;
    unsigned int high = 0, low = 0;
    if (swscanf_s(key.c_str(), L"luid_0x%x_0x%x", &high, &low) != 2) return GpuAdapterType::Unknown;
    ComPtr<IDXCoreAdapter> adapter;
    LUID luid{low, static_cast<LONG>(high)};
    bool integrated = false, hardware = false;
    if (SUCCEEDED(factory->GetAdapterByLuid(luid, IID_PPV_ARGS(&adapter))) &&
        SUCCEEDED(adapter->GetProperty(DXCoreAdapterProperty::IsHardware, &hardware)) && hardware &&
        SUCCEEDED(adapter->GetProperty(DXCoreAdapterProperty::IsIntegrated, &integrated))) {
        return integrated ? GpuAdapterType::Integrated : GpuAdapterType::Discrete;
    }
    return GpuAdapterType::Unknown;
}

void ClassifyGpuAdapters(const std::vector<std::wstring>& keys, std::map<std::wstring, GpuAdapterType>& gpu_types) {
    if (keys.empty()) return;
    // DXCore reports integrated/discrete for this exact LUID, including Intel
    // discrete and AMD integrated devices. Optional on older Windows 10 builds.
    HMODULE module = LoadLibraryExW(L"dxcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) return;
    using CreateFactory = HRESULT(WINAPI*)(REFIID, void**);
    auto create = reinterpret_cast<CreateFactory>(GetProcAddress(module, "DXCoreCreateAdapterFactory"));
    {
        ComPtr<IDXCoreAdapterFactory> factory;
        if (create && SUCCEEDED(create(IID_PPV_ARGS(&factory)))) {
            for (const auto& key : keys) {
                const auto type = QueryGpuAdapterType(factory.Get(), key);
                if (type != GpuAdapterType::Unknown) gpu_types[key] = type;
            }
        }
    }
    FreeLibrary(module);
}

std::vector<std::wstring> EnumerateDisabledPciDisplayAdapters() {
    std::vector<std::wstring> disabled;
    HDEVINFO devInfo = SetupDiGetClassDevsW(&GUID_DEVCLASS_DISPLAY, nullptr, nullptr, DIGCF_PRESENT);
    if (devInfo == INVALID_HANDLE_VALUE) return disabled;

    HMODULE cfgmgr = LoadLibraryExW(L"cfgmgr32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    using GetDevNodeStatusFn = CONFIGRET(WINAPI*)(PULONG, PULONG, DEVINST, ULONG);
    auto getStatus = cfgmgr ? reinterpret_cast<GetDevNodeStatusFn>(GetProcAddress(cfgmgr, "CM_Get_DevNode_Status")) : nullptr;

    if (getStatus) {
        SP_DEVINFO_DATA devData{};
        devData.cbSize = sizeof(SP_DEVINFO_DATA);
        for (DWORD index = 0; SetupDiEnumDeviceInfo(devInfo, index, &devData); ++index) {
            ULONG status = 0, problem = 0;
            if (getStatus(&status, &problem, devData.DevInst, 0) != CR_SUCCESS) continue;
            if ((status & DN_HAS_PROBLEM) == 0 ||
                (problem != CM_PROB_DISABLED && problem != CM_PROB_HARDWARE_DISABLED)) {
                continue;
            }
            wchar_t instanceId[512]{};
            if (SetupDiGetDeviceInstanceIdW(devInfo, &devData, instanceId, _countof(instanceId), nullptr) &&
                IsPciDisplayInstance(instanceId)) {
                disabled.emplace_back(instanceId);
            }
        }
    }

    if (cfgmgr) FreeLibrary(cfgmgr);
    SetupDiDestroyDeviceInfoList(devInfo);
    return disabled;
}

bool IsPawnIoInstalled() {
    if (SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT)) {
        if (SC_HANDLE svc = OpenServiceW(scm, L"PawnIO", SERVICE_QUERY_STATUS)) {
            CloseServiceHandle(svc);
            CloseServiceHandle(scm);
            return true;
        }
        CloseServiceHandle(scm);
    }
    wchar_t pf[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"ProgramFiles", pf, _countof(pf)) > 0) {
        const std::wstring sysPath = std::wstring(pf) + L"\\PawnIO\\PawnIO.sys";
        if (GetFileAttributesW(sysPath.c_str()) != INVALID_FILE_ATTRIBUTES) return true;
    }
    return false;
}
} // namespace

// NVAPI Thermal Settings structure
#pragma pack(push, 8)
struct NV_GPU_THERMAL_SETTINGS_V2 {
    unsigned int version;
    unsigned int count;
    struct {
        int controller;
        int defaultMinTemp;
        int defaultMaxTemp;
        int currentTemp;
        int target;
    } sensor[3];
};
struct NV_GPU_DYNAMIC_PSTATES_INFO {
    unsigned version,flags;
    struct {unsigned present:1;unsigned reserved:31;unsigned percentage;} utilization[8];
};
static_assert(sizeof(NV_GPU_THERMAL_SETTINGS_V2)==68);
static_assert(sizeof(NV_GPU_DYNAMIC_PSTATES_INFO)==72);
#pragma pack(pop)

HardwareMonitor::HardwareMonitor() = default;

HardwareMonitor::~HardwareMonitor() {
    m_stop = true;
    m_wake.notify_all();
    if (m_worker.joinable()) m_worker.join();
}

void HardwareMonitor::CloseSensors() {
    if (m_gpu_query) PdhCloseQuery(m_gpu_query);
    m_ohm.reset();
    if (m_hNvApi) {
        FreeLibrary(m_hNvApi);
        m_hNvApi = nullptr;
    }
}

void HardwareMonitor::Init() {
    if (m_worker.joinable()) return;
    DetectGpuType();
    m_worker = std::thread([this]() {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        try {
            InitializeSensors();
            while (!m_stop) {
                const auto sample_started=std::chrono::steady_clock::now();
                ReadSensors(); Publish();
                std::unique_lock lock(m_wait_mutex);
                m_wake.wait_until(lock, sample_started+std::chrono::milliseconds(m_interval_ms.load()), [this]() { return m_stop.load(); });
            }
        } catch (...) {
            m_cpu_temp=m_gpu_temp=m_gpu_usage=-1;
            m_cpu_temperature_source = m_gpu_temperature_source = L"Unavailable";
            m_sensor_error=L"Sensor worker failed. Other monitoring remains available.";
            Publish();
        }
        CloseSensors();
        if (SUCCEEDED(com)) CoUninitialize();
    });
}

bool HardwareMonitor::WaitForFirstSample(std::chrono::milliseconds timeout) {
    std::unique_lock lock(m_snapshot_mutex);
    return m_ready_cv.wait_for(lock, timeout, [this]() { return m_ready; });
}

void HardwareMonitor::Publish() {
    {
        std::lock_guard lock(m_snapshot_mutex);
        m_published_at = std::chrono::steady_clock::now();
        m_published_cpu=m_cpu_temp; m_published_gpu=m_gpu_temp; m_published_usage=m_gpu_usage;
        m_published_available=m_available; m_published_prefix=m_gpu_prefix;
        m_published_has_dedicated_gpu = m_has_dedicated_gpu;
        m_inventory_ready = true;
        m_published_cpu_temperature_summary = m_cpu_temperature_history.Record(
            m_published_at, m_cpu_temp, m_cpu_temperature_source);
        m_published_gpu_temperature_summary = m_gpu_temperature_history.Record(
            m_published_at, m_gpu_temp, m_gpu_temperature_source, m_gpu_temperature_id);
        m_published_status=BuildStatus(); m_ready=true;
        m_published_process_gpu = m_process_gpu;
        m_published_active_adapter_process_gpu = m_active_adapter_process_gpu;
    }
    m_ready_cv.notify_all();
}

void HardwareMonitor::InitializeSensors() {
    DetectGpuType();
    if (InitPdhGpu()) m_available = true;

    if (TryInitNvApi()) {
        m_available = true;
    }
    if ((m_cpu_requested || (m_gpu_requested && !m_using_nvapi)) && TryInitOpenHardware()) {
        m_available = true;
    }
}

void HardwareMonitor::DetectGpuType() {
    HMODULE dxgi=LoadLibraryExW(L"dxgi.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(!dxgi)return;
    using CreateFactory=HRESULT(WINAPI*)(REFIID,void**);
    auto create=reinterpret_cast<CreateFactory>(GetProcAddress(dxgi,"CreateDXGIFactory1"));
    std::map<std::wstring, unsigned> vendors;
    bool complete = false;
    {
        ComPtr<IDXGIFactory1> factory;
        if(create&&SUCCEEDED(create(IID_PPV_ARGS(&factory)))){
            for(UINT i=0;;++i){
                ComPtr<IDXGIAdapter1> adapter;
                const auto status = factory->EnumAdapters1(i, &adapter);
                if (status != S_OK) {
                    complete = status == DXGI_ERROR_NOT_FOUND;
                    break;
                }
                DXGI_ADAPTER_DESC1 desc{};
                if (FAILED(adapter->GetDesc1(&desc))) break;
                if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) continue;
                const auto key=std::format(L"luid_0x{:08x}_0x{:08x}",static_cast<unsigned>(desc.AdapterLuid.HighPart),desc.AdapterLuid.LowPart);
                vendors[key] = desc.VendorId;
            }
        }
    }
    FreeLibrary(dxgi);
    // Keep the previous inventory if display reconfiguration interrupted enumeration.
    if (!complete) return;
    std::erase_if(m_gpu_types, [&](const auto& entry) { return !vendors.contains(entry.first); });
    std::vector<std::wstring> unclassified;
    for (const auto& [key, vendor] : vendors) {
        if (!m_gpu_types.contains(key)) unclassified.push_back(key);
    }
    ClassifyGpuAdapters(unclassified, m_gpu_types);
    m_gpu_vendors = std::move(vendors);
    m_disabled_pci_displays = EnumerateDisabledPciDisplayAdapters();
    m_hardware_gpu_count = m_gpu_vendors.size();
    m_nvidia_gpu_count = std::count_if(m_gpu_vendors.begin(), m_gpu_vendors.end(),
        [](const auto& entry) { return entry.second == 0x10DE; });
    m_has_dedicated_gpu = HasDedicatedGpu(m_gpu_types, m_disabled_pci_displays);
    if (!m_gpu_vendors.contains(GpuAdapterKey(m_active_gpu_engine))) m_active_gpu_engine.clear();
    if (m_hardware_gpu_count == 1) m_gpu_prefix = GetActiveGpuLabel(m_gpu_vendors.begin()->first);
    else m_gpu_prefix = GetActiveGpuLabel(m_active_gpu_engine);
    m_last_adapter_scan = GetTickCount64();
    {
        std::lock_guard lock(m_snapshot_mutex);
        m_published_has_dedicated_gpu = m_has_dedicated_gpu;
        m_published_prefix = m_gpu_prefix;
        m_inventory_ready = true;
    }
}

bool HardwareMonitor::InitPdhGpu() {
    if (m_gpu_query) PdhCloseQuery(m_gpu_query);
    m_gpu_query = nullptr;
    m_gpu_counter = nullptr;
    auto status = PdhOpenQueryW(nullptr, 0, &m_gpu_query);
    if (status == ERROR_SUCCESS)
        status = PdhAddEnglishCounterW(m_gpu_query,
            L"\\GPU Engine(*)\\Utilization Percentage", 0, &m_gpu_counter);
    if (status != ERROR_SUCCESS) {
        if (m_gpu_query) PdhCloseQuery(m_gpu_query);
        m_gpu_query = nullptr;
        m_gpu_error = L"GPU performance counters unavailable: " + std::to_wstring(status);
        return false;
    }
    PdhCollectQueryData(m_gpu_query);
    return true;
}

void HardwareMonitor::PollPdhGpu() {
    m_active_adapter_process_gpu.clear();
    if (!m_gpu_query) {
        const auto now = GetTickCount64();
        if (now - m_gpu_retry < 10000) return;
        m_gpu_retry = now;
        if (!InitPdhGpu()) return;
    }
    if (PdhCollectQueryData(m_gpu_query) != ERROR_SUCCESS) { m_process_gpu.clear();
        PdhCloseQuery(m_gpu_query);
        m_gpu_query = nullptr;
        return;
    }
    DWORD bytes = 0, count = 0;
    auto status = PdhGetFormattedCounterArrayW(m_gpu_counter, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100,
        &bytes, &count, nullptr);
    if (status != PDH_MORE_DATA || bytes == 0) { m_process_gpu.clear(); return; }
    std::vector<BYTE> buffer(bytes);
    auto items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(buffer.data());
    status = PdhGetFormattedCounterArrayW(m_gpu_counter, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100,
        &bytes, &count, items);
    if (status != ERROR_SUCCESS) return;
    std::vector<std::pair<std::wstring, double>> samples;
    for (DWORD i = 0; i < count; ++i) {
        if (items[i].szName && (items[i].FmtValue.CStatus == PDH_CSTATUS_VALID_DATA ||
            items[i].FmtValue.CStatus == PDH_CSTATUS_NEW_DATA))
            samples.emplace_back(items[i].szName, items[i].FmtValue.doubleValue);
    }
    std::wstring selected_engine;
    const auto usage = AggregateGpuEngines(samples, m_gpu_vendors, &selected_engine, m_active_gpu_engine);
    m_process_gpu = AggregateProcessGpuUsage(samples, m_gpu_vendors,
        GpuAdapterKey(selected_engine), &m_active_adapter_process_gpu);
    if (usage >= 0) {
        m_gpu_usage = usage;
        m_gpu_source = L"Windows GPU Engine counters (busiest physical engine)";
        m_active_gpu_engine = selected_engine;
        m_gpu_prefix = GetActiveGpuLabel(selected_engine);
        m_gpu_error.clear();
    }
}

std::wstring HardwareMonitor::GetActiveGpuLabel(const std::wstring& engine) {
    const auto key = GpuAdapterKey(engine);
    if (key.empty()) return L"GPU:";
    if (m_gpu_vendors.contains(key) && !m_gpu_types.contains(key)) {
        ClassifyGpuAdapters({key}, m_gpu_types);
        m_has_dedicated_gpu = HasDedicatedGpu(m_gpu_types, m_disabled_pci_displays);
    }
    return SelectGpuPrefix(engine, m_gpu_types, m_has_dedicated_gpu);
}

std::wstring HardwareMonitor::GetStatus() const {
    std::lock_guard lock(m_snapshot_mutex);
    const auto now = std::chrono::steady_clock::now();
    return m_published_status + L"\r\nRecent CPU samples:" + m_cpu_temperature_history.DescribeRecentSamples(now) +
        L"\r\nRecent GPU samples:" + m_gpu_temperature_history.DescribeRecentSamples(now);
}

std::wstring HardwareMonitor::BuildStatus() const {
    return L"LibreHardwareMonitor: " + (m_using_ohm ? std::wstring(L"loaded") : L"unavailable") +
        L"\r\nPawnIO driver: " + (IsPawnIoInstalled() ? std::wstring(L"installed") : std::wstring(L"not installed")) +
        L"\r\nProvider message: " + m_sensor_error +
        L"\r\nCPU temperature: " + std::to_wstring(m_cpu_temp) +
        L" C\r\nCPU source: " + m_cpu_temperature_source + L"\r\nGPU temperature: " + std::to_wstring(m_gpu_temp) +
        L" C\r\nGPU load: " + std::to_wstring(m_gpu_usage) + L" %\r\nGPU source: " + m_gpu_source +
        L"\r\nGPU temperature source: "+m_gpu_temperature_source+
        L"\r\nGPU label: " + m_gpu_prefix + L"\r\nActive engine: " + m_active_gpu_engine +
        L"\r\nDedicated GPU present: " + (m_has_dedicated_gpu ? std::wstring(L"yes") : std::wstring(L"no")) +
        L"\r\nDisabled PCI display adapters: " + std::to_wstring(m_disabled_pci_displays.size()) +
        L"\r\nHardware GPU adapters: "+std::to_wstring(m_hardware_gpu_count)+L" (NVIDIA: "+std::to_wstring(m_nvidia_gpu_count)+L")"+
        L"\r\n" + m_gpu_error +
        L"\r\nNegative values mean unavailable. CPU package sensors can require administrator rights "
        L"and the PawnIO driver (bundled in Setup prerequisites). ACPI thermal zones are not reported as CPU temperature. "
        L"GPU temperatures without an unambiguous adapter match are unavailable.\r\n";
}

bool HardwareMonitor::TryInitOpenHardware() {
    m_last_managed_attempt=GetTickCount64();
    // Only attempt if OpenHardwareMonitorApi.dll loads cleanly
    HMODULE hDll = LoadLibraryW(L"OpenHardwareMonitorApi.dll");
    if (!hDll) {
        m_sensor_error = L"Bridge load failed: Windows error " + std::to_wstring(GetLastError()) +
            L". Check the Microsoft Visual C++ x64 runtime and DLL dependencies.";
        return false;
    }

    FreeLibrary(hDll);
    try {
        m_ohm = OpenHardwareMonitorApi::CreateInstance();
        if (m_ohm) {
            m_managed_cpu=m_cpu_requested;
            m_managed_gpu=m_gpu_requested && !m_using_nvapi;
            m_ohm->SetCpuEnable(m_managed_cpu);
            m_ohm->SetGpuEnable(m_managed_gpu);
            m_ohm->SetHddEnable(false);
            m_ohm->SetMainboardEnable(false);
            m_using_ohm = true;
            m_available = true;
            return true;
        }
        m_sensor_error = OpenHardwareMonitorApi::GetErrorMessage();
    } catch (...) {
        m_sensor_error = L"Sensor bridge initialization failed.";
        m_ohm.reset();
        m_using_ohm = false;
    }

    return false;
}

bool HardwareMonitor::TryInitNvApi() {
    m_hNvApi = LoadLibraryW(L"nvapi64.dll");
    if (!m_hNvApi) return false;

    m_nvapi_QueryInterface = reinterpret_cast<NvAPI_QueryInterface_t>(
        GetProcAddress(m_hNvApi, "nvapi_QueryInterface")
    );
    if (!m_nvapi_QueryInterface) {
        FreeLibrary(m_hNvApi);
        m_hNvApi = nullptr;
        return false;
    }

    m_NvAPI_Initialize = reinterpret_cast<NvAPI_Initialize_t>(
        m_nvapi_QueryInterface(0x0150E828)
    );
    m_NvAPI_EnumPhysicalGPUs = reinterpret_cast<NvAPI_EnumPhysicalGPUs_t>(
        m_nvapi_QueryInterface(0xE5AC921F)
    );
    m_NvAPI_GPU_GetDynamicPstatesInfo = reinterpret_cast<NvAPI_GPU_GetDynamicPstatesInfo_t>(
        m_nvapi_QueryInterface(0x60DED2ED)
    );
    m_NvAPI_GPU_GetThermalSettings = reinterpret_cast<NvAPI_GPU_GetThermalSettings_t>(
        m_nvapi_QueryInterface(0xE3640A56)
    );

    if (!m_NvAPI_Initialize || !m_NvAPI_EnumPhysicalGPUs) {
        FreeLibrary(m_hNvApi);
        m_hNvApi = nullptr;
        return false;
    }

    if (m_NvAPI_Initialize() != 0) {
        FreeLibrary(m_hNvApi);
        m_hNvApi = nullptr;
        return false;
    }

    if (m_NvAPI_EnumPhysicalGPUs(m_nvGpuHandles, &m_nvGpuCount) != 0 || m_nvGpuCount <= 0) {
        FreeLibrary(m_hNvApi);
        m_hNvApi = nullptr;
        return false;
    }

    m_using_nvapi = true;
    return true;
}

void HardwareMonitor::ReadSensors() {
    if (m_rescan_adapters.exchange(false) || GetTickCount64() - m_last_adapter_scan >= 5000) DetectGpuType();
    if (m_has_dedicated_gpu && m_nvidia_gpu_count > 0 && !m_using_nvapi) TryInitNvApi();
    m_cpu_temp = m_gpu_temp = m_gpu_usage = -1.0;
    m_cpu_temperature_source=L"Unavailable";
    m_gpu_temperature_source=L"Unavailable";
    m_gpu_temperature_id.clear();

    const bool need_cpu=m_cpu_requested;
    const bool need_gpu=m_gpu_requested && m_has_dedicated_gpu && !m_using_nvapi;
    // Retry a bridge that loaded before its driver became ready, rather than
    // leaving a missing CPU reading unavailable for the entire session.
    if(need_cpu&&m_using_ohm&&GetCpuTemp()<0&&GetTickCount64()-m_last_managed_attempt>=30000){
        m_ohm.reset();m_using_ohm=false;
        TryInitOpenHardware();
    }
    if (!m_using_ohm && (need_cpu||need_gpu) &&
        (m_last_managed_attempt==0 || GetTickCount64()-m_last_managed_attempt>=60000)) TryInitOpenHardware();

    if (m_using_ohm && m_ohm && (need_cpu || need_gpu)) {
      try {
        if (need_cpu!=m_managed_cpu) {m_ohm->SetCpuEnable(need_cpu);m_managed_cpu=need_cpu;}
        if (need_gpu!=m_managed_gpu) {m_ohm->SetGpuEnable(need_gpu);m_managed_gpu=need_gpu;}
        m_ohm->GetHardwareInfo();

        m_sensor_error = OpenHardwareMonitorApi::GetErrorMessage();
        if(need_cpu){
            const auto cpu=SelectCpuTemperature(m_ohm->AllCpuTemperature());
            m_cpu_temp = cpu.value;
            if (cpu.value > 0.0) m_cpu_temperature_source = cpu.source + L" (LibreHardwareMonitor)";
            else if (m_sensor_error.empty() && !IsPawnIoInstalled()) {
                m_sensor_error = L"PawnIO driver is not installed. Run TrafficMonitorPlus Setup or prerequisites\\PawnIO_setup.exe as administrator.";
            }
        }
        if(need_gpu){
            float gpu_t = m_ohm->GpuTemperature();
            if (CanUseUnidentifiedGpuSensor(m_hardware_gpu_count) &&
                std::isfinite(gpu_t) && gpu_t > 0.0f && gpu_t <= 150.0f) {
                m_gpu_temp = static_cast<double>(gpu_t);
                m_gpu_temperature_source = L"LibreHardwareMonitor (sensor type unavailable)";
                m_gpu_temperature_id = m_gpu_vendors.begin()->first;
            }
            float gpu_u = m_ohm->GpuUsage();
            if (std::isfinite(gpu_u) && gpu_u >= 0.0f && gpu_u <= 100.0f) m_gpu_usage = static_cast<double>(gpu_u);
        }
      } catch (...) {
        // A failed optional provider must not stop basic system telemetry.
        m_sensor_error = L"Sensor provider failed during polling.";
        m_using_ohm = false;
        m_ohm.reset();
      }
    }
    m_gpu_source = m_gpu_usage >= 0 ? L"LibreHardwareMonitor" : L"Unavailable";
    if (!m_has_dedicated_gpu) {
        m_gpu_temp = m_gpu_usage = -1.0;
        m_gpu_source = L"Hidden (no dedicated GPU)";
        m_gpu_temperature_source = L"Hidden (no dedicated GPU)";
        m_process_gpu.clear();
        m_active_adapter_process_gpu.clear();
        return;
    }
    if(!CanUseUnidentifiedGpuSensor(m_hardware_gpu_count)){m_gpu_temp=m_gpu_usage=-1;m_gpu_temperature_source=L"Unavailable (adapter identity ambiguous)";}
    PollPdhGpu();
    if (m_using_nvapi && ((m_gpu_requested && m_gpu_temp < 0) || m_gpu_usage < 0)) {
        PollNvApi();
    }
    if(!CanUseUnidentifiedGpuSensor(m_hardware_gpu_count)&&m_gpu_source==L"LibreHardwareMonitor")m_gpu_source=L"Unavailable (GPU identity ambiguous)";

}

void HardwareMonitor::PollNvApi() {
    if (!m_using_nvapi || m_nvGpuCount <= 0) return;

    int* primaryGpu = m_nvGpuHandles[0];
    // The legacy bridge/NVAPI handles have no per-adapter LUID. Only use the
    // sole NVIDIA handle when it unambiguously matches the active PDH adapter.
    if(m_nvGpuCount!=1||m_nvidia_gpu_count!=1)return;
    std::wstring adapter_key;
    if(m_gpu_source==L"Windows GPU Engine counters (busiest physical engine)"){
        adapter_key=GpuAdapterKey(m_active_gpu_engine);
        const auto vendor=m_gpu_vendors.find(adapter_key);
        if(vendor==m_gpu_vendors.end()||!CanUseNvidiaSensor(vendor->second,m_nvidia_gpu_count,m_nvGpuCount))return;
    }else{
        // PDH may have stopped after an integrated-GPU sample. A fallback
        // NVIDIA temperature must replace that old label as well as the value.
        m_gpu_prefix=L"GPU:";
        for (const auto& [key, vendor] : m_gpu_vendors) {
            if (vendor != 0x10DE) continue;
            adapter_key = key;
            m_gpu_prefix = GetActiveGpuLabel(key);
            break;
        }
    }

    // Read GPU usage %
    if (m_gpu_usage < 0 && m_NvAPI_GPU_GetDynamicPstatesInfo) {
        // Public NVIDIA API, including its explicit domain-presence flag.
        // A zero-filled unsupported domain is not a measured idle GPU.
        NV_GPU_DYNAMIC_PSTATES_INFO usages{};
        usages.version=sizeof(usages)|(1u<<16);
        if (m_NvAPI_GPU_GetDynamicPstatesInfo(primaryGpu,&usages) == 0) {
            if (usages.utilization[0].present&&usages.utilization[0].percentage <= 100) {
                m_gpu_usage = static_cast<double>(usages.utilization[0].percentage);
                m_gpu_source = L"NVIDIA NVAPI";
            }
        }
    }

    // Read GPU temperature (°C)
    if (m_gpu_requested && m_gpu_temp < 0 && m_NvAPI_GPU_GetThermalSettings) {
        NV_GPU_THERMAL_SETTINGS_V2 settings{};
        settings.version = sizeof(NV_GPU_THERMAL_SETTINGS_V2) | (2 << 16);
        if (m_NvAPI_GPU_GetThermalSettings(primaryGpu, 15, &settings) == 0) {
            for(unsigned i=0;i<(std::min)(settings.count,3u);++i)if(settings.sensor[i].target==1&&settings.sensor[i].currentTemp>0&&settings.sensor[i].currentTemp<=150) {
                m_gpu_temp = static_cast<double>(settings.sensor[i].currentTemp);
                m_gpu_temperature_source = L"GPU core (NVIDIA NVAPI)";
                m_gpu_temperature_id = std::format(L"{}:{}:{}", adapter_key, settings.sensor[i].controller, i);
                break;
            }
        }
    }
}

} // namespace tmp
