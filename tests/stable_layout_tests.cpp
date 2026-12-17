#include "pch.h"
#include "config/settings.h"
#include "rendering/d2d_renderer.h"
#include "rendering/text_renderer.h"
#include "rendering/theme.h"
#include <iostream>
int main() {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    HWND hwnd = CreateWindowExW(0, L"STATIC", L"Layout regression test", WS_POPUP, 0,0,1200,120,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    int failures=0;
    {
        tmp::D2DRenderer renderer;
        if(!hwnd || !renderer.Init(hwnd)) return 1;
        renderer.SetFont(L"Segoe UI",13,true);
        tmp::Theme theme; theme.Init(true);
        tmp::TextRenderer text(&renderer,&theme);
        auto settings=tmp::Settings::GetDefaults();
        tmp::TelemetryData low{},high{},generic{};
        low.gpu_prefix=L"iGPU:";low.cpu_usage_percent=1;low.cpu_temp_celsius=35;
        high.gpu_prefix=L"dGPU:";high.cpu_usage_percent=100;high.cpu_temp_celsius=95;
        high.download_bytes_per_sec=5000000000.0;high.upload_bytes_per_sec=999999;
        auto items=settings.GetEnabledItemsSorted();
        auto first=text.PrepareItems(low,items,true);
        auto second=text.PrepareItems(high,items,true);
        auto third=text.PrepareItems(generic,items,true);
        if(first.size()!=second.size()||first.size()!=third.size())return 1;
        bool checked_generic_gpu=false;
        bool changing_color=false;
        auto same=[](D2D1_COLOR_F a,D2D1_COLOR_F b){return std::abs(a.r-b.r)<0.001f&&std::abs(a.g-b.g)<0.001f&&std::abs(a.b-b.b)<0.001f;};
        for(size_t i=0;i<first.size();++i) {
            if(first[i].width!=second[i].width || first[i].label_width!=second[i].label_width || first[i].value_width!=second[i].value_width)++failures;
            if(first[i].width!=third[i].width || first[i].label_width!=third[i].label_width || first[i].value_width!=third[i].value_width)++failures;
            if(third[i].item==tmp::DisplayItem::GpuUsage){checked_generic_gpu=true;if(third[i].label!=L"GPU:")++failures;}
            if(!same(second[i].label_color, theme.GetLabelColor()))++failures;
            if(first[i].value_color.r!=second[i].value_color.r || first[i].value_color.g!=second[i].value_color.g)changing_color=true;
        }
        if(!checked_generic_gpu||!changing_color)++failures;
        for(double speed:{0.0,99.95*1024,999.99*1024,99.95*1024*1024,999.9*1024*1024,10.0*1024*1024*1024}) {
            auto sample=low;sample.download_bytes_per_sec=speed;
            auto prepared=text.PrepareItems(sample,{{tmp::DisplayItem::DownloadSpeed,{true,0,L""}}},true);
            renderer.SetFont(L"Segoe UI", prepared.front().value_font_size, true);
            if(renderer.MeasureText(prepared.front().value).width>prepared.front().value_width)++failures;
        }
        renderer.SetFont(L"Segoe UI",13,true);
        // 3-digit spikes (100%, 100°C, 999.9M/s) must shrink font size to fit fixed slot width instead of expanding or overlapping.
        {
            auto spike3 = low;
            spike3.cpu_usage_percent = 100.0;
            spike3.cpu_temp_celsius = 100.0;
            spike3.ram_usage_percent = 100.0;
            spike3.download_bytes_per_sec = 999.9 * 1024 * 1024;
            auto prep2 = text.PrepareItems(low, settings.GetEnabledItemsSorted(), true);
            auto prep3 = text.PrepareItems(spike3, settings.GetEnabledItemsSorted(), true);
            for (size_t i = 0; i < prep3.size(); ++i) {
                if (prep3[i].value_width != prep2[i].value_width) ++failures;
                renderer.SetFont(L"Segoe UI", prep3[i].value_font_size, true);
                if (renderer.MeasureText(prep3[i].value).width > prep3[i].value_width) ++failures;
                if ((prep3[i].item == tmp::DisplayItem::CpuUsage || prep3[i].item == tmp::DisplayItem::CpuTemp ||
                     prep3[i].item == tmp::DisplayItem::RamUsage || prep3[i].item == tmp::DisplayItem::DownloadSpeed) &&
                    prep3[i].value_font_size >= prep3[i].font_size) {
                    std::cerr << "Expected 3-digit value to shrink font size for item " << static_cast<int>(prep3[i].item) << "\n";
                    ++failures;
                }
            }
            renderer.SetFont(L"Segoe UI",13,true);
        }
        // Explicit configured boundary checks, independent of live measurements.
        settings.cpu_alert_threshold=80;settings.gpu_color_threshold=80;
        settings.temp_alert_threshold=60;settings.download_color_threshold_mbps=10;
        text.SetThresholds(settings);
        auto colourFor=[&](tmp::DisplayItem metric,double value) {
            auto sample=low;
            sample.cpu_usage_percent=value;sample.gpu_usage_percent=value;
            sample.cpu_temp_celsius=sample.gpu_temp_celsius=value;sample.download_bytes_per_sec=sample.upload_bytes_per_sec=value*1024*1024;
            auto prepared=text.PrepareItems(sample,{{metric,{true,0,L""}}},true);
            return prepared.front().value_color;
        };
        // Assert actual palette colours, rather than deriving expectations from the palette.
        const auto white=D2D1::ColorF(D2D1::ColorF::White);
        const auto yellow=tmp::Theme::ColorRefToD2D(RGB(255,216,58));
        const auto orange=tmp::Theme::ColorRefToD2D(RGB(255,140,0));
        const auto red=tmp::Theme::ColorRefToD2D(RGB(255,23,68));
        if(!same(theme.GetLabelColor(),white)||!same(theme.GetAccentColor(),white)){
            std::cerr<<"Default labels/arrows must be white\n";++failures;
        }
        settings.cpu_alert_threshold=settings.ram_alert_threshold=settings.gpu_color_threshold=90;
        settings.temp_alert_threshold=80;
        settings.download_color_threshold_mbps=settings.upload_color_threshold_mb=80;
        settings.battery_color_threshold_w=settings.frequency_color_threshold_ghz=80;
        text.SetThresholds(settings);
        auto spike = high;
        spike.cpu_temperature_summary = {56.7, 95, L"CPU Package"};
        spike.gpu_temp_celsius = 91;
        spike.gpu_temperature_summary = {59.4, 91, L"GPU core"};
        tmp::DisplayItemConfig temp_without_units{true, 1, L""};
        temp_without_units.show_unit = false;
        const auto temperatures = text.PrepareItems(spike, {{tmp::DisplayItem::CpuTemp, {true, 0, L""}},
            {tmp::DisplayItem::GpuTemp, temp_without_units}}, true);
        if (temperatures.size() != 2 || temperatures[0].value != L"57\u00b0C" || temperatures[1].value != L"59" ||
            same(temperatures[0].value_color, red) || same(temperatures[1].value_color, red)) {
            std::cerr << "Temperatures must show rounded smoothed values without flashing red on a single raw spike\n";
            ++failures;
        }
        auto sustained = spike;
        sustained.cpu_temperature_summary = {82.0, 95, L"CPU Package"};
        sustained.gpu_temperature_summary = {81.0, 91, L"GPU core"};
        const auto hot_temperatures = text.PrepareItems(sustained, {{tmp::DisplayItem::CpuTemp, {true, 0, L""}},
            {tmp::DisplayItem::GpuTemp, temp_without_units}}, true);
        if (hot_temperatures.size() != 2 || !same(hot_temperatures[0].value_color, red) || !same(hot_temperatures[1].value_color, red)) {
            std::cerr << "Sustained high smoothed temperatures must reach thermal alert red\n";
            ++failures;
        }
        const std::map<tmp::DisplayItem,COLORREF> custom_values={{tmp::DisplayItem::CpuUsage,RGB(0,255,0)}};
        for(auto metric:{tmp::DisplayItem::CpuUsage,tmp::DisplayItem::GpuUsage,tmp::DisplayItem::RamUsage,
                         tmp::DisplayItem::BatteryWattage,tmp::DisplayItem::CpuFrequency}) {
            auto color=[&](double value){
                auto sample=low;
                sample.cpu_usage_percent=sample.gpu_usage_percent=sample.ram_usage_percent=value;
                sample.cpu_temp_celsius=sample.gpu_temp_celsius=value;
                sample.battery_wattage=-value;sample.cpu_freq_ghz=value;
                sample.download_bytes_per_sec=sample.upload_bytes_per_sec=value*1024*1024;
                auto prepared=text.PrepareItems(sample,{{metric,{true,0,L""}}},true,nullptr,&custom_values);
                return prepared.front().value_color;
            };
            const bool network=metric==tmp::DisplayItem::DownloadSpeed||metric==tmp::DisplayItem::UploadSpeed;
            const bool usage = metric == tmp::DisplayItem::CpuUsage || metric == tmp::DisplayItem::GpuUsage ||
                               metric == tmp::DisplayItem::RamUsage;
            const bool temperature = metric == tmp::DisplayItem::CpuTemp || metric == tmp::DisplayItem::GpuTemp;
            const double warm = network ? 150.0 / 1024 : usage || temperature
                ? (metric == tmp::DisplayItem::RamUsage ? 35.0 : 65.0) : 40.0;
            const double yellowPoint = temperature ? 60.0 : warm;
            const double hot = network ? (metric == tmp::DisplayItem::DownloadSpeed ? 16.0 : 20.0)
                : usage ? 85.0 : temperature ? 70.0 : 60.0;
            const double limit = usage ? 95.0 : 80.0;
            for(auto [value,expected]:std::vector<std::pair<double,D2D1_COLOR_F>>{
                    {0,white},{yellowPoint,yellow},{hot,orange},{limit,red},{120,red}}) {
                if(!same(color(value),expected)) {
                    std::cerr<<"Incorrect intensity colour for "<<tmp::GetItemKey(metric)<<" at "<<value<<"\n";
                    ++failures;
                }
            }
            // Each band must contain intermediate shades, and crossing its
            // boundary by a tiny amount must never cause a visible colour jump.
            if (usage) {
                const double start = metric == tmp::DisplayItem::RamUsage ? 30.0 : 60.0;
                for (auto [point, expected] : std::vector<std::pair<double, D2D1_COLOR_F>>{
                         {start, white}, {start + 5.0, yellow}, {80.0, yellow},
                         {85.0, orange}, {90.0, orange}, {95.0, red}}) {
                    if (!same(color(point), expected)) {
                        std::cerr << "Incorrect usage transition at " << point << "\n";
                        ++failures;
                    }
                }
                for (double point : {start + 2.5, 82.5, 92.5}) {
                    if (same(color(point), color(point - 2.5)) || same(color(point), color(point + 2.5))) {
                        std::cerr << "Usage transition must change gradually\n";
                        ++failures;
                    }
                }
                continue;
            }
            double start=0;
            for(double end:{warm,hot,limit}){
                const auto middle=color((start+end)/2);
                if(same(middle,color(start))||same(middle,color(end))){
                    std::cerr<<"Colour still snaps within a band\n";++failures;
                }
                const auto before=color(end-0.00001),after=color(end+0.00001);
                if(!same(before,after)){
                    std::cerr<<"Discontinuous colour at boundary\n";++failures;
                }
                start=end;
            }
        }
        settings.temp_alert_threshold = 90;
        text.SetThresholds(settings);
        for (auto metric : {tmp::DisplayItem::CpuTemp, tmp::DisplayItem::GpuTemp}) {
            for (auto [value, expected] : std::vector<std::pair<double, D2D1_COLOR_F>>{
                     {47, white}, {48, white}, {53, yellow}, {70, yellow},
                     {75, orange}, {90, orange}, {95, red}, {100, red}}) {
                if (!same(colourFor(metric, value), expected)) {
                    std::cerr << "Incorrect temperature transition at " << value << "\n";
                    ++failures;
                }
            }
            for (double value : {50.5, 72.5, 92.5}) {
                if (same(colourFor(metric, value), colourFor(metric, value - 2.5)) ||
                    same(colourFor(metric, value), colourFor(metric, value + 2.5))) {
                    std::cerr << "Temperature transition must change gradually\n";
                    ++failures;
                }
            }
        }
        settings.download_color_threshold_mbps = 10;
        settings.upload_color_threshold_mb = 5;
        text.SetThresholds(settings);
        for (auto metric : {tmp::DisplayItem::DownloadSpeed, tmp::DisplayItem::UploadSpeed}) {
            const double fullRed = metric == tmp::DisplayItem::DownloadSpeed
                ? 1250000.0 / (1024.0 * 1024.0) : 5.0;
            for (auto [value, expected] : std::vector<std::pair<double, D2D1_COLOR_F>>{
                     {0, white}, {fullRed * 0.4, metric == tmp::DisplayItem::DownloadSpeed ? yellow : orange},
                     {fullRed * 0.6, orange}, {fullRed * 0.8, orange}, {fullRed, red}}) {
                if (!same(colourFor(metric, value), expected)) {
                    std::cerr << "Incorrect network transition at " << value << "\n";
                    ++failures;
                }
            }
            if (same(colourFor(metric, fullRed * 0.9), orange) ||
                same(colourFor(metric, fullRed * 0.9), red)) {
                std::cerr << "Network red transition must change gradually\n";
                ++failures;
            }
        }
        settings.cpu_alert_threshold=80;settings.gpu_color_threshold=80;
        settings.temp_alert_threshold=60;settings.download_color_threshold_mbps=10;
        text.SetThresholds(settings);
        if(same(colourFor(tmp::DisplayItem::CpuUsage,39),theme.GetThermalColor(0)) ||
           !same(colourFor(tmp::DisplayItem::CpuUsage,60),theme.GetThermalColor(.25f)) ||
           !same(colourFor(tmp::DisplayItem::CpuUsage,70),theme.GetThermalColor(.5f)) ||
           !same(colourFor(tmp::DisplayItem::CpuUsage,80),theme.GetThermalColor(1)) ||
           !same(colourFor(tmp::DisplayItem::CpuTemp,60),theme.GetThermalColor(1)) ||
           !same(colourFor(tmp::DisplayItem::DownloadSpeed,10),theme.GetThermalColor(1)) ||
           !same(colourFor(tmp::DisplayItem::GpuUsage,80),theme.GetThermalColor(1)))++failures;
        renderer.BeginDraw();
        const auto width1=text.RenderTwoRows(first,0,0,8,20);
        const auto width2=text.RenderTwoRows(second,0,0,8,20);
        renderer.EndDraw();
        if(width1!=width2)++failures;
        const auto& hits = text.GetHitItems();
        if (hits.size() != second.size()) {
            std::cerr << "HitItems count mismatch\n";
            ++failures;
        } else {
            const auto& first_hit = hits.front();
            const auto probed = tmp::TextRenderer::HitTest(hits, (first_hit.rect.left + first_hit.rect.right) * 0.5f,
                                                           (first_hit.rect.top + first_hit.rect.bottom) * 0.5f);
            if (!probed.has_value() || probed->item != first_hit.item) {
                std::cerr << "HitTest failed to locate rendered item\n";
                ++failures;
            }
        }
        // Auto Compact adds a small gap between the traffic and CPU columns.
        {
            const float gap = static_cast<float>(settings.item_spacing);
            renderer.BeginDraw();
            const float compact_width = text.RenderAutoCompact(first, 2, 1, gap, 42, 20);
            const auto compact_hits = text.GetHitItems();
            const float updated_width = text.RenderAutoCompact(second, 2, 1, gap, 42, 20);
            renderer.EndDraw();
            if (compact_hits.size() != 7 || compact_width != updated_width) {
                std::cerr << "Compact columns must stay in place as readings change\n";
                ++failures;
            } else {
                for (size_t next : {2u, 4u, 6u}) {
                    const float expected_gap = gap + (next == 2 ? 1.0f : 0.0f);
                    if (std::abs(compact_hits[next].rect.left - compact_hits[next - 1].rect.right - expected_gap) > 0.01f) {
                        std::cerr << "Unexpected compact column gap before item " << next << "\n";
                        ++failures;
                    }
                }
            }
        }
        // Integrated-only layout: GPU usage & GPU temp filtered out; CPU + CPU temp on row 0, RAM directly below CPU on row 1.
        {
            auto igpu_defaults = tmp::Settings::GetDefaults();
            auto igpu_enabled = igpu_defaults.GetEnabledItemsSorted();
            tmp::FilterMetricsForHardware(igpu_enabled, false);
            auto igpu_data = low;
            igpu_data.has_dedicated_gpu = false;
            igpu_data.ram_usage_percent = 53.0;
            auto igpu_prepared = text.PrepareItems(igpu_data, igpu_enabled, true);
            renderer.BeginDraw();
            const float compact_w = text.RenderAutoCompact(igpu_prepared, 2, 1, static_cast<float>(igpu_defaults.item_spacing), 42, 20);
            renderer.EndDraw();
            const auto& igpu_hits = text.GetHitItems();
            const tmp::HitItem *cpu_hit = nullptr, *cpu_temp_hit = nullptr, *ram_hit = nullptr;
            bool saw_gpu = false;
            for (const auto& h : igpu_hits) {
                if (h.item == tmp::DisplayItem::CpuUsage) cpu_hit = &h;
                else if (h.item == tmp::DisplayItem::CpuTemp) cpu_temp_hit = &h;
                else if (h.item == tmp::DisplayItem::RamUsage) ram_hit = &h;
                else if (h.item == tmp::DisplayItem::GpuUsage || h.item == tmp::DisplayItem::GpuTemp) saw_gpu = true;
            }
            if (saw_gpu || !cpu_hit || !cpu_temp_hit || !ram_hit || compact_w <= 0.0f ||
                std::abs(cpu_hit->rect.top - cpu_temp_hit->rect.top) > 0.5f ||
                cpu_temp_hit->rect.left < cpu_hit->rect.right ||
                ram_hit->rect.top <= cpu_hit->rect.top ||
                std::abs(ram_hit->rect.left - cpu_hit->rect.left) > 0.5f) {
                std::cerr << "Integrated-only compact layout did not pair CPU+CpuTemp on top row and RAM below CPU\n";
                ++failures;
            }
        }
        settings.items[tmp::DisplayItem::GpuUsage].font_size=18;
        settings.items[tmp::DisplayItem::GpuUsage].value_width=120;
        settings.items[tmp::DisplayItem::CpuUsage].show_unit=false;
        settings.items[tmp::DisplayItem::CpuTemp].show_unit=true;
        auto customized=text.PrepareItems(high,settings.GetEnabledItemsSorted(),true);
        for(const auto& item:customized){
            if(item.item==tmp::DisplayItem::GpuUsage && (item.font_size!=18 || item.value_width!=120))++failures;
            if(item.item==tmp::DisplayItem::CpuUsage && item.value.find(L'%')!=std::wstring::npos)++failures;
            if(item.item==tmp::DisplayItem::CpuTemp && item.value.find(L"\u00b0C")==std::wstring::npos)++failures;
        }
    }
    DestroyWindow(hwnd); CoUninitialize();
    if(failures)std::cerr<<failures<<" layout failures\n";
    return failures?1:0;
}
