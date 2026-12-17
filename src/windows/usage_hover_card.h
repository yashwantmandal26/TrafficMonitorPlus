// TrafficMonitorPlus - Compact Direct2D Taskbar Hover Card
// Copyright (C) 2026 Yashwant Mandal
#pragma once
#include "pch.h"
#include "rendering/d2d_renderer.h"
#include "rendering/window_palette.h"
#include "telemetry/usage_history.h"
#include "types.h"

namespace tmp {

struct HoverProcessRow {
    std::wstring name;
    DWORD pid = 0;
    std::wstring value;
    bool operator==(const HoverProcessRow&) const = default;
};

class UsageHoverCard {
public:
    UsageHoverCard() = default;
    ~UsageHoverCard();

    UsageHoverCard(const UsageHoverCard&) = delete;
    UsageHoverCard& operator=(const UsageHoverCard&) = delete;

    void SetDarkAppearance(bool dark);
    bool Init(HINSTANCE hInstance);
    void ShowAt(POINT anchor_screen, bool above_anchor, DisplayItem metric = DisplayItem::DownloadSpeed);
    void Hide();
    bool IsVisible() const;

    void UpdateUsage(const std::wstring& date, const UsageTotal& today);
    void UpdateProcesses(std::vector<HoverProcessRow> rows);
    void UpdateTemperature(double latest, const TemperatureSummary& summary);

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    void Reposition(POINT anchor_screen, bool above_anchor);
    bool Render();

    HWND m_hwnd = nullptr;
    HINSTANCE m_hInstance = nullptr;
    bool m_registered = false;
    WindowPalette m_palette;
    std::unique_ptr<D2DRenderer> m_renderer;

    std::wstring m_date;
    UsageTotal m_today{};
    DisplayItem m_metric = DisplayItem::DownloadSpeed;
    std::vector<HoverProcessRow> m_process_rows;
    std::array<std::wstring, 3> m_temperatures;

    static constexpr int kLogicalWidth = 224;
    static constexpr int kLogicalHeight = 116;
};

} // namespace tmp
