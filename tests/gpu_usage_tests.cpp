#include "telemetry/gpu_usage.h"
#include <iostream>
#include <limits>
int main() {
    int failed = 0;
    auto check = [&](double actual, double expected) {
        if (actual != expected) { std::cerr << actual << " != " << expected << '\n'; ++failed; }
    };
    const std::map<std::wstring, unsigned> hardware = {
        {L"luid_0x00000000_0x00000001", 0x8086}, {L"luid_0x00000000_0x00000002", 0x10DE}
    };
    auto aggregate = [&](const std::vector<std::pair<std::wstring, double>>& samples,
                         std::wstring* selected = nullptr, const std::wstring& preferred = {}) {
        return tmp::AggregateGpuEngines(samples, hardware, selected, preferred);
    };
    check(aggregate({}), -1);
    check(aggregate({
        {L"pid_1_luid_0x0_0x1_phys_0_eng_0_engtype_3D",40},
        {L"pid_1_luid_0x0_0x1_phys_0_eng_0_engtype_3D",40}}),40);
    check(aggregate({{L"invalid", 20}}), -1);
    std::wstring selected;
    const std::wstring igpu = L"luid_0x0_0x1_phys_0_eng_0";
    const std::wstring dgpu = L"luid_0x0_0x2_phys_0_eng_0";
    check(aggregate({
        {L"pid_1_" + igpu + L"_engtype_3D", 5},
        {L"pid_2_" + dgpu + L"_engtype_3D", 80}}, &selected), 80);
    if (selected != dgpu) ++failed;
    check(aggregate({
        {L"pid_1_" + igpu + L"_engtype_3D", 90},
        {L"pid_2_" + dgpu + L"_engtype_3D", 0}}, &selected), 90);
    if (selected != igpu) ++failed;
    check(aggregate({
        {L"pid_1_" + igpu + L"_engtype_3D", 0},
        {L"pid_2_" + dgpu + L"_engtype_3D", 0}}, &selected, dgpu), 0);
    if (selected != dgpu) ++failed;
    check(aggregate({
        {L"pid_1_luid_0x0_0x1_phys_0_eng_0_engtype_3D", 20},
        {L"pid_2_luid_0x0_0x1_phys_0_eng_0_engtype_3D", 30},
        {L"pid_1_luid_0x0_0x1_phys_0_eng_1_engtype_Copy", 40}}), 50);
    check(aggregate({
        {L"pid_1_luid_0x0_0x1_phys_0_eng_0_engtype_3D", 60},
        {L"pid_1_luid_0x0_0x2_phys_0_eng_0_engtype_3D", 70}}), 70);
    check(aggregate({
        {L"pid_1_luid_0x0_0x1_phys_0_eng_0_engtype_3D", 120}}), 100);
    check(aggregate({
        {L"pid_1_luid_0x0_0x1_phys_0_eng_0_engtype_3D", std::numeric_limits<double>::quiet_NaN()}}), -1);

    // The same counter layout seen on the RTX 4050 system with a software renderer.
    const std::wstring nvidia = L"luid_0x00000000_0x0000C6F4_phys_0_eng_0";
    const std::wstring software = L"pid_1_luid_0x00000000_0x0000DA82_phys_0_eng_0_engtype_3D";
    const std::map<std::wstring, unsigned> nvidia_only = {{L"luid_0x00000000_0x0000c6f4", 0x10DE}};
    const auto idle_nvidia = L"pid_2_" + nvidia + L"_engtype_3D";
    check(tmp::AggregateGpuEngines({{software, 0.04}, {idle_nvidia, 0}}, nvidia_only, &selected), 0);
    if (selected != nvidia) {
        std::cerr << "Software renderer displaced the idle NVIDIA adapter\n";
        ++failed;
    }
    check(tmp::AggregateGpuEngines({{software, 0}}, nvidia_only, &selected), -1);
    if (!selected.empty()) {
        std::cerr << "Software-only counters must leave the vendor fallback available\n";
        ++failed;
    }
    check(tmp::AggregateGpuEngines({{idle_nvidia, 5}}, {}), -1);

    const std::wstring igpu_key = L"luid_0x00000000_0x00000001";
    const std::wstring dgpu_key = L"luid_0x00000000_0x00000002";
    const std::map<std::wstring, tmp::GpuAdapterType> igpu_only = {
        {igpu_key, tmp::GpuAdapterType::Integrated}
    };
    const std::map<std::wstring, tmp::GpuAdapterType> multi_igpu = {
        {igpu_key, tmp::GpuAdapterType::Integrated},
        {dgpu_key, tmp::GpuAdapterType::Integrated}
    };
    const std::map<std::wstring, tmp::GpuAdapterType> unknown_only = {
        {igpu_key, tmp::GpuAdapterType::Unknown}
    };
    const std::map<std::wstring, tmp::GpuAdapterType> hybrid = {
        {igpu_key, tmp::GpuAdapterType::Integrated},
        {dgpu_key, tmp::GpuAdapterType::Discrete}
    };
    const std::map<std::wstring, tmp::GpuAdapterType> dgpu_only = {
        {dgpu_key, tmp::GpuAdapterType::Discrete}
    };
    auto check_label = [&](const std::wstring& actual, const std::wstring& expected, const char* msg) {
        if (actual != expected) { std::cerr << msg << '\n'; ++failed; }
    };
    if (tmp::HasDedicatedGpu(igpu_only) || tmp::HasDedicatedGpu(multi_igpu) ||
        tmp::HasDedicatedGpu(unknown_only) || tmp::HasDedicatedGpu({})) {
        std::cerr << "Devices without a discrete adapter must not report a dedicated GPU\n";
        ++failed;
    }
    if (!tmp::HasDedicatedGpu(hybrid) || !tmp::HasDedicatedGpu(dgpu_only)) {
        std::cerr << "Devices with a discrete adapter must report a dedicated GPU\n";
        ++failed;
    }
    check_label(tmp::SelectGpuPrefix(igpu, igpu_only, false), L"GPU:", "Integrated-only device must show GPU:");
    check_label(tmp::SelectGpuPrefix(igpu, multi_igpu, false), L"GPU:", "Multi-iGPU device without dGPU must show GPU:");
    check_label(tmp::SelectGpuPrefix(igpu, unknown_only, false), L"GPU:", "Unknown GPU type must show GPU:");
    check_label(tmp::SelectGpuPrefix(L"", igpu_only, false), L"GPU:", "Empty engine without dGPU must show GPU:");
    check_label(tmp::SelectGpuPrefix(igpu, hybrid, true), L"iGPU:", "Hybrid active iGPU must show iGPU:");
    check_label(tmp::SelectGpuPrefix(dgpu, hybrid, true), L"dGPU:", "Hybrid active dGPU must show dGPU:");
    check_label(tmp::SelectGpuPrefix(L"", hybrid, true), L"GPU:", "Hybrid with no active engine must show GPU:");
    check_label(tmp::SelectGpuPrefix(dgpu, dgpu_only, true), L"dGPU:", "Dedicated-only device must show dGPU:");

    // Disabled dedicated GPU detection (e.g. dGPU disabled in Device Manager while iGPU stays active)
    const std::vector<std::wstring> disabled_nvidia = {L"PCI\\VEN_10DE&DEV_28A1&SUBSYS_80051B61&REV_A1\\4&14912CF9&0&0008"};
    const std::vector<std::wstring> disabled_amd = {L"PCI\\VEN_1002&DEV_73EF&SUBSYS_00001002&REV_C7\\4&12345&0&0008"};
    const std::vector<std::wstring> disabled_virtual = {L"ROOT\\DISPLAY\\0000", L"SWD\\DRIVERENUM\\VirtualAdapter"};
    if (!tmp::HasDedicatedGpu(igpu_only, disabled_nvidia)) {
        std::cerr << "Disabled NVIDIA dGPU alongside iGPU must be detected as having a dGPU\n";
        ++failed;
    }
    if (!tmp::HasDedicatedGpu(igpu_only, disabled_amd)) {
        std::cerr << "Disabled AMD PCI dGPU alongside iGPU must be detected as having a dGPU\n";
        ++failed;
    }
    if (tmp::HasDedicatedGpu(igpu_only, disabled_virtual)) {
        std::cerr << "Disabled virtual/software display adapter must not count as a dGPU\n";
        ++failed;
    }
    check_label(tmp::SelectGpuPrefix(igpu, igpu_only, tmp::HasDedicatedGpu(igpu_only, disabled_nvidia)),
        L"iGPU:", "Laptop with disabled dGPU must display iGPU: while running on iGPU");

    // Per-process GPU utilization aggregation
    std::map<unsigned long, double> active_adapter_usage;
    const auto proc_gpu = tmp::AggregateProcessGpuUsage({
        {L"pid_100_luid_0x0_0x1_phys_0_eng_0_engtype_3D", 12.5},
        {L"pid_100_luid_0x0_0x1_phys_0_eng_0_engtype_3D", 18.0},
        {L"pid_100_luid_0x0_0x1_phys_0_eng_1_engtype_Copy", 6.0},
        {L"pid_100_luid_0x0_0x2_phys_0_eng_0_engtype_3D", 34.0},
        {L"pid_200_luid_0x0_0x2_phys_0_eng_0_engtype_3D", 140.0},
        {software, 50.0},
        {L"pid_0_luid_0x0_0x1_phys_0_eng_0_engtype_3D", 30.0},
        {L"pid_4_luid_0x0_0x1_phys_0_eng_0_engtype_3D", 30.0}
    }, hardware, tmp::GpuAdapterKey(igpu), &active_adapter_usage);
    if (proc_gpu.size() != 2 || proc_gpu.at(100) != 34.0 || proc_gpu.at(200) != 100.0) {
        std::cerr << "AggregateProcessGpuUsage mismatch\n";
        ++failed;
    }
    if (active_adapter_usage != std::map<unsigned long, double>{{100, 18.0}}) {
        std::cerr << "Process usage must match the active GPU adapter\n";
        ++failed;
    }
    return failed ? 1 : 0;
}
