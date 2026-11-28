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
    return failed ? 1 : 0;
}
