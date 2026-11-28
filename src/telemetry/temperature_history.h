#pragma once
#include "types.h"
#include <deque>

namespace tmp {

class TemperatureHistory {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr auto AverageWindow = std::chrono::seconds(3);
    static constexpr auto PeakWindow = std::chrono::seconds(30);

    TemperatureSummary Record(Clock::time_point now, double celsius, const std::wstring& sensor,
                              const std::wstring& sensor_id = {}) {
        while (!m_samples.empty() && now - m_samples.front().time >= PeakWindow) {
            m_samples.pop_front();
        }
        const bool valid = std::isfinite(celsius) && celsius > 0.0 && celsius <= 150.0;
        m_samples.push_back({now, valid ? celsius : -1.0, sensor, sensor_id});
        if (!valid) return {};

        double sum = 0.0;
        size_t count = 0;
        double peak = celsius;
        for (auto it = m_samples.rbegin(); it != m_samples.rend(); ++it) {
            if (it->celsius < 0.0 || it->sensor != sensor || it->sensor_id != sensor_id) break;
            peak = (std::max)(peak, it->celsius);
            if (now - it->time < AverageWindow) {
                sum += it->celsius;
                ++count;
            }
        }
        return {sum / count, peak, sensor};
    }

    std::wstring DescribeRecentSamples(Clock::time_point now) const {
        std::wstring text;
        size_t count = 0;
        for (auto it = m_samples.rbegin(); it != m_samples.rend() && count < 5; ++it, ++count) {
            auto age = now - it->time;
            if (age >= PeakWindow) break;
            const auto reading = it->celsius < 0.0 ? L"--" : std::format(L"{:.1f} C", it->celsius);
            text += std::format(L"\r\n  {:.1f}s ago: {} ({})", std::chrono::duration<double>(age).count(),
                                reading, it->sensor);
        }
        return text.empty() ? L" (none)" : text;
    }

private:
    struct Sample {
        Clock::time_point time;
        double celsius;
        std::wstring sensor;
        std::wstring sensor_id;
    };
    std::deque<Sample> m_samples;
};

} // namespace tmp
