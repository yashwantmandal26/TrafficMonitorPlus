// TrafficMonitorPlus - Compact Direct2D Daily Data Usage Hover Card
// Copyright (C) 2026 Yashwant Mandal
#pragma once
#include "pch.h"
#include "rendering/d2d_renderer.h"
#include "telemetry/usage_history.h"

namespace tmp {

class UsageHoverCard {
public:
    UsageHoverCard() = default;
    ~UsageHoverCard();

    UsageHoverCard(const UsageHoverCard&) = delete;
    UsageHoverCard& operator=(const UsageHoverCard&) = delete;

    bool Init(HINSTANCE hInstance);
    void ShowAt(POINT anchor_screen, bool above_anchor);
    void Hide();
    bool IsVisible() const;

    void UpdateUsage(const std::wstring& date, const UsageTotal& today);

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    void Reposition(POINT anchor_screen, bool above_anchor);
    void Render();

    HWND m_hwnd = nullptr;
    HINSTANCE m_hInstance = nullptr;
    bool m_registered = false;
    std::unique_ptr<D2DRenderer> m_renderer;

    std::wstring m_date;
    UsageTotal m_today{};

    static constexpr int kLogicalWidth = 224;
    static constexpr int kLogicalHeight = 116;
};

} // namespace tmp
