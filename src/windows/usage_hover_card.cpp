// TrafficMonitorPlus - Compact Direct2D Taskbar Hover Card
// Copyright (C) 2026 Yashwant Mandal
#include "pch.h"
#include "windows/usage_hover_card.h"
#include "rendering/dpi_helper.h"
#include "utils/string_utils.h"

namespace tmp {

namespace {
constexpr const wchar_t* kUsageHoverClassName = L"TrafficMonitorPlusUsageHover";

const wchar_t* MetricTitle(DisplayItem metric) {
    switch (metric) {
        case DisplayItem::CpuTemp: return L"CPU temperature";
        case DisplayItem::GpuTemp: return L"GPU temperature";
        case DisplayItem::CpuUsage: return L"Top CPU processes";
        case DisplayItem::GpuUsage: return L"Top GPU processes";
        case DisplayItem::RamUsage: return L"Top RAM processes";
        default: return L"Daily data usage";
    }
}
} // namespace

UsageHoverCard::~UsageHoverCard() {
    if (m_hwnd) {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
}

void UsageHoverCard::SetDarkAppearance(bool dark) {
    if (m_palette.IsDark() == dark) return;
    m_palette.SetDark(dark);
    if (m_hwnd) InvalidateRect(m_hwnd, nullptr, FALSE);
}

bool UsageHoverCard::Init(HINSTANCE hInstance) {
    if (m_hwnd) return true;
    m_hInstance = hInstance;

    if (!m_registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(WNDCLASSEXW);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = UsageHoverCard::WndProc;
        wc.hInstance = hInstance;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kUsageHoverClassName;
        if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
        m_registered = true;
    }

    m_hwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_LAYERED,
        kUsageHoverClassName,
        L"TrafficMonitorPlus Usage",
        WS_POPUP,
        0, 0, kLogicalWidth, kLogicalHeight,
        nullptr, nullptr, hInstance, this
    );
    if (!m_hwnd) return false;

    m_renderer = std::make_unique<D2DRenderer>();
    if (!m_renderer->Init(m_hwnd, D2DRenderer::Surface::AlphaLayered)) {
        m_renderer.reset();
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
        return false;
    }
    m_renderer->SetFont(L"Segoe UI", 12.0f, false);
    return true;
}

void UsageHoverCard::ShowAt(POINT anchor_screen, bool above_anchor, DisplayItem metric) {
    if (!m_hwnd) return;
    m_metric = metric;
    SetWindowTextW(m_hwnd, MetricTitle(metric));
    Reposition(anchor_screen, above_anchor);
    // Commit the layered bitmap before exposing the popup to the compositor.
    if (!Render() && !Render()) {
        Hide();
        return;
    }
    if (!IsVisible()) ShowWindow(m_hwnd, SW_SHOWNA);
}

void UsageHoverCard::Hide() {
    if (m_hwnd && IsWindowVisible(m_hwnd)) {
        ShowWindow(m_hwnd, SW_HIDE);
    }
}

bool UsageHoverCard::IsVisible() const {
    return m_hwnd && IsWindowVisible(m_hwnd);
}

void UsageHoverCard::UpdateUsage(const std::wstring& date, const UsageTotal& today) {
    if (m_date == date && m_today.download == today.download && m_today.upload == today.upload) return;
    m_date = date;
    m_today = today;
    if (IsVisible() && m_metric == DisplayItem::DownloadSpeed) {
        InvalidateRect(m_hwnd, nullptr, FALSE);
    }
}

void UsageHoverCard::UpdateProcesses(std::vector<HoverProcessRow> rows) {
    if (m_process_rows == rows) return;
    m_process_rows = std::move(rows);
    if (IsVisible() && (m_metric == DisplayItem::CpuUsage || m_metric == DisplayItem::GpuUsage ||
                        m_metric == DisplayItem::RamUsage)) InvalidateRect(m_hwnd, nullptr, FALSE);
}

void UsageHoverCard::UpdateTemperature(double latest, const TemperatureSummary& summary) {
    const double displayed = EffectiveTemperature(latest, summary);
    std::array readings{FormatTemperature(displayed), FormatTemperature(latest),
                        FormatTemperature(displayed < 0 ? -1.0 : summary.peak_celsius)};
    if (readings == m_temperatures) return;
    m_temperatures = std::move(readings);
    if (IsVisible() && (m_metric == DisplayItem::CpuTemp || m_metric == DisplayItem::GpuTemp)) {
        InvalidateRect(m_hwnd, nullptr, FALSE);
    }
}

LRESULT CALLBACK UsageHoverCard::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    UsageHoverCard* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = static_cast<UsageHoverCard*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<UsageHoverCard*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);

    switch (msg) {
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_NCHITTEST:
            return HTTRANSPARENT;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(hwnd, &ps);
            self->Render();
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_DESTROY:
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void UsageHoverCard::Reposition(POINT anchor_screen, bool above_anchor) {
    if (!m_hwnd) return;
    HMONITOR monitor = MonitorFromPoint(anchor_screen, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{sizeof(mi)};
    GetMonitorInfoW(monitor, &mi);

    UINT dpi = DpiHelper::GetDpiForWindow(m_hwnd);
    if (HMODULE shcore = LoadLibraryW(L"shcore.dll")) {
        using GetMonitorDpi = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
        if (auto getDpi = reinterpret_cast<GetMonitorDpi>(GetProcAddress(shcore, "GetDpiForMonitor"))) {
            UINT dy = 96;
            getDpi(monitor, 0, &dpi, &dy);
        }
        FreeLibrary(shcore);
    }
    const float scale = static_cast<float>(dpi) / 96.0f;
    const int scaled_w = static_cast<int>(std::ceil(kLogicalWidth * scale));
    const int scaled_h = static_cast<int>(std::ceil(kLogicalHeight * scale));

    int x = anchor_screen.x - (scaled_w / 2);
    int y = above_anchor ? (anchor_screen.y - scaled_h - 10) : (anchor_screen.y + 10);

    const RECT rc = mi.rcWork;
    if (x < rc.left + 8) x = rc.left + 8;
    if (x + scaled_w > rc.right - 8) x = rc.right - scaled_w - 8;
    if (y < rc.top + 8) y = anchor_screen.y + 10;
    if (y + scaled_h > rc.bottom - 8) y = rc.bottom - scaled_h - 8;

    SetWindowPos(m_hwnd, HWND_TOPMOST, x, y, scaled_w, scaled_h, SWP_NOACTIVATE);
}

bool UsageHoverCard::Render() {
    if (!m_renderer || !m_hwnd) return false;
    RECT client{};
    GetClientRect(m_hwnd, &client);
    if (client.right <= 0 || client.bottom <= 0) return false;

    m_renderer->Resize(static_cast<UINT>(client.right), static_cast<UINT>(client.bottom));
    m_palette.RefreshContrast();
    if (!m_renderer->BeginDraw()) return false;
    auto* target = m_renderer->GetTarget();

    float dx = 96.0f, dy = 96.0f;
    target->GetDpi(&dx, &dy);
    const float scale = (std::min)(
        static_cast<float>(client.right) / static_cast<float>(kLogicalWidth),
        static_cast<float>(client.bottom) / static_cast<float>(kLogicalHeight));
    target->SetTransform(D2D1::Matrix3x2F::Scale(scale / (dx / 96.0f), scale / (dy / 96.0f)));

    const auto ink = m_palette.Ink(0xF1F5FC);
    const auto muted = m_palette.Ink(0x9BAAC2);
    const auto blue = m_palette.Ink(0x8AB4FF);
    const auto mint = m_palette.Ink(0x7CE3C4);
    const auto border = m_palette.Border(0x2C3A50);
    const auto divider = m_palette.Border(0x253348);

    const float W = static_cast<float>(kLogicalWidth);
    const float H = static_cast<float>(kLogicalHeight);
    m_palette.DrawBackground(*m_renderer, D2D1::RectF(0, 0, W, H), 10.0f);

    auto draw_text = [&](const std::wstring& value, float x, float y, float width, float size, D2D1_COLOR_F color, bool bold) {
        m_renderer->SetFont(L"Segoe UI", size, bold);
        m_renderer->DrawText(value, D2D1::RectF(x, y, x + width, y + size * 1.55f + 2), color);
    };
    auto draw_right = [&](const std::wstring& value, float right_x, float y, float size, D2D1_COLOR_F color, bool bold) {
        m_renderer->SetFont(L"Segoe UI", size, bold);
        const float w = m_renderer->MeasureText(value).width;
        m_renderer->DrawText(value, D2D1::RectF(right_x - w, y, right_x + 2, y + size * 1.55f + 2), color);
    };

    m_palette.DrawCard(*m_renderer, D2D1::RectF(10.0f, 32.0f, W - 10.0f, H - 10.0f), 8);

    if (m_metric == DisplayItem::CpuTemp || m_metric == DisplayItem::GpuTemp) {
        draw_text(MetricTitle(m_metric), 12.0f, 9.0f, W - 24.0f, 11.5f, ink, true);
        constexpr const wchar_t* labels[] = {L"Taskbar reading", L"Latest sample", L"30-second peak"};
        for (size_t i = 0; i < m_temperatures.size(); ++i) {
            const float y = 38.0f + static_cast<float>(i) * 21.0f;
            draw_text(labels[i], 20.0f, y, 120.0f, 11.5f, ink, false);
            const auto& reading = m_temperatures[i];
            draw_right(reading == L"--" || reading.empty() ? L"Unavailable" : reading,
                       W - 20.0f, y, 11.5f, i == 0 ? m_palette.Accent() : ink, true);
        }
    } else if (m_metric != DisplayItem::DownloadSpeed) {
        draw_text(MetricTitle(m_metric), 12.0f, 9.0f, W - 24.0f, 11.5f, ink, true);
        if (m_process_rows.empty()) {
            draw_text(L"No measured process activity", 20.0f, 59.0f, W - 40.0f, 11.5f, muted, false);
        }
        for (size_t i = 0; i < m_process_rows.size(); ++i) {
            const auto& [name, pid, value] = m_process_rows[i];
            const float y = 38.0f + static_cast<float>(i) * 21.0f;
            m_renderer->SetFont(L"Segoe UI", 11.5f, true);
            const float name_width = W - 52.0f - m_renderer->MeasureText(value).width;
            m_renderer->SetFont(L"Segoe UI", 11.5f, false);
            auto label = std::format(L"{} ({})", name, pid);
            if (m_renderer->MeasureText(label).width > name_width) {
                label = name;
                if (m_renderer->MeasureText(label).width > name_width) {
                    const float ellipsis_width = m_renderer->MeasureText(L"\u2026").width;
                    while (!label.empty() && m_renderer->MeasureText(label).width + ellipsis_width > name_width) {
                        if (label.back() >= 0xDC00 && label.back() <= 0xDFFF) label.pop_back();
                        if (!label.empty()) label.pop_back();
                    }
                    label += L'\u2026';
                }
            }
            draw_text(label, 20.0f, y, name_width, 11.5f, ink, false);
            draw_right(value, W - 20.0f, y, 11.5f, m_palette.Accent(), true);
        }
    } else {
        const std::wstring title = m_date.empty() ? L"Today" : std::format(L"Today ({})", m_date);
        draw_text(title, 12.0f, 9.0f, W - 56.0f, 11.5f, ink, true);

        m_palette.DrawControl(*m_renderer, D2D1::RectF(W - 48.0f, 8.0f, W - 11.0f, 25.0f), 6, true, false);
        draw_right(L"DATA", W - 17.0f, 10.0f, 9.0f, m_palette.OnAccent(), true);

        draw_text(L"\u2193  Download", 20.0f, 38.0f, 100.0f, 11.5f, blue, false);
        draw_right(FormatMemory(m_today.download), W - 20.0f, 38.0f, 11.5f, ink, true);

        draw_text(L"\u2191  Upload", 20.0f, 59.0f, 100.0f, 11.5f, mint, false);
        draw_right(FormatMemory(m_today.upload), W - 20.0f, 59.0f, 11.5f, ink, true);

        m_renderer->DrawLine(D2D1::Point2F(20.0f, 80.5f), D2D1::Point2F(W - 20.0f, 80.5f), divider, 1.0f);

        draw_text(L"Combined", 20.0f, 84.5f, 100.0f, 11.5f, muted, false);
        draw_right(FormatMemory(m_today.Combined()), W - 20.0f, 84.5f, 11.5f, m_palette.Accent(), true);
    }

    // Outer border
    m_renderer->DrawRoundedRect(D2D1::RectF(0.5f, 0.5f, W - 0.5f, H - 0.5f), 10.0f, border, 1.0f);

    target->SetTransform(D2D1::Matrix3x2F::Identity());
    return m_renderer->EndDraw() == S_OK;
}

} // namespace tmp
