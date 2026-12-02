#pragma once
#include "types.h"
#include <deque>

namespace tmp {

class TemperatureHistory {
public:
    using Clock = std::chrono::steady_clock;
    // Exponential moving average time constant (seconds) so instantaneous CPU
    // hotspot spikes behave smoothly like GPU die temperatures regardless of poll rate.
    static constexpr double SmoothingTauSeconds = 8.0;
    static constexpr auto PeakWindow = std::chrono::seconds(30);

    TemperatureSummary Record(Clock::time_point now, double celsius, const std::wstring& sensor,
                              const std::wstring& sensor_id = {}) {
        while (!m_samples.empty() && now - m_samples.front().time >= PeakWindow) {
            m_samples.pop_front();
        }
        const bool valid = std::isfinite(celsius) && celsius > 0.0 && celsius <= 150.0;
        m_samples.push_back({now, valid ? celsius : -1.0, sensor, sensor_id});
        if (!valid) {
            m_ema_celsius = -1.0;
            m_ema_time = {};
            m_ema_sensor.clear();
            m_ema_sensor_id.clear();
            return {};
        }

        const bool same_stream = m_ema_celsius >= 0.0 &&
            m_ema_sensor == sensor &&
            m_ema_sensor_id == sensor_id &&
            now - m_ema_time < PeakWindow;
        if (!same_stream) {
            m_ema_celsius = celsius;
        } else {
            const double dt = std::chrono::duration<double>(now - m_ema_time).count();
            if (dt > 0.0) {
                const double alpha = 1.0 - std::exp(-dt / SmoothingTauSeconds);
                m_ema_celsius += alpha * (celsius - m_ema_celsius);
            }
        }
        m_ema_time = now;
        m_ema_sensor = sensor;
        m_ema_sensor_id = sensor_id;

        double peak = celsius;
        for (auto it = m_samples.rbegin(); it != m_samples.rend(); ++it) {
            if (it->celsius < 0.0 || it->sensor != sensor || it->sensor_id != sensor_id) break;
            peak = (std::max)(peak, it->celsius);
        }
        return {m_ema_celsius, peak, sensor};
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
    double m_ema_celsius = -1.0;
    Clock::time_point m_ema_time{};
    std::wstring m_ema_sensor;
    std::wstring m_ema_sensor_id;
};

} // namespace tmp
