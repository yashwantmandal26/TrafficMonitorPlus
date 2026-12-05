// TrafficMonitorPlus - Compact Direct2D Daily Data Usage Hover Card
// Copyright (C) 2026 Yashwant Mandal
#include "pch.h"
#include "windows/usage_hover_card.h"
#include "rendering/dpi_helper.h"
#include "utils/string_utils.h"

namespace tmp {

namespace {
constexpr const wchar_t* kUsageHoverClassName = L"TrafficMonitorPlusUsageHover";
} // namespace

UsageHoverCard::~UsageHoverCard() {
    if (m_hwnd) {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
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
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
        kUsageHoverClassName,
        L"Today's Data Usage",
        WS_POPUP,
        0, 0, kLogicalWidth, kLogicalHeight,
        nullptr, nullptr, hInstance, this
    );
    if (!m_hwnd) return false;

    DWORD corner = 2; // DWMWCP_ROUND
    DwmSetWindowAttribute(m_hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &corner, sizeof(corner));

    m_renderer = std::make_unique<D2DRenderer>();
    if (!m_renderer->Init(m_hwnd)) return false;
    m_renderer->SetFont(L"Segoe UI", 12.0f, false);
    return true;
}

void UsageHoverCard::ShowAt(POINT anchor_screen, bool above_anchor) {
    if (!m_hwnd) return;
    Reposition(anchor_screen, above_anchor);
    if (!IsVisible()) {
        ShowWindow(m_hwnd, SW_SHOWNA);
    }
    InvalidateRect(m_hwnd, nullptr, FALSE);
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
    if (IsVisible()) {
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

void UsageHoverCard::Render() {
    if (!m_renderer || !m_hwnd) return;
    RECT client{};
    GetClientRect(m_hwnd, &client);
    if (client.right <= 0 || client.bottom <= 0) return;

    m_renderer->Resize(static_cast<UINT>(client.right), static_cast<UINT>(client.bottom));
    if (!m_renderer->BeginDraw(D2D1::ColorF(0x111826))) return;

    auto* target = m_renderer->GetTarget();
    if (!target) {
        m_renderer->EndDraw();
        return;
    }

    float dx = 96.0f, dy = 96.0f;
    target->GetDpi(&dx, &dy);
    const float scale = (std::min)(
        static_cast<float>(client.right) / static_cast<float>(kLogicalWidth),
        static_cast<float>(client.bottom) / static_cast<float>(kLogicalHeight));
    target->SetTransform(D2D1::Matrix3x2F::Scale(scale / (dx / 96.0f), scale / (dy / 96.0f)));

    const auto ink = D2D1::ColorF(0xF1F5FC);
    const auto muted = D2D1::ColorF(0x9BAAC2);
    const auto blue = D2D1::ColorF(0x8AB4FF);
    const auto mint = D2D1::ColorF(0x7CE3C4);
    const auto border = D2D1::ColorF(0x2C3A50);
    const auto card_bg = D2D1::ColorF(0x182233);
    const auto divider = D2D1::ColorF(0x253348);

    const float W = static_cast<float>(kLogicalWidth);
    const float H = static_cast<float>(kLogicalHeight);

    auto draw_text = [&](const std::wstring& value, float x, float y, float width, float size, D2D1_COLOR_F color, bool bold) {
        m_renderer->SetFont(L"Segoe UI", size, bold);
        m_renderer->DrawText(value, D2D1::RectF(x, y, x + width, y + size * 1.55f + 2), color);
    };
    auto draw_right = [&](const std::wstring& value, float right_x, float y, float size, D2D1_COLOR_F color, bool bold) {
        m_renderer->SetFont(L"Segoe UI", size, bold);
        const float w = m_renderer->MeasureText(value).width;
        m_renderer->DrawText(value, D2D1::RectF(right_x - w, y, right_x + 2, y + size * 1.55f + 2), color);
    };

    // Header: Today + date
    const std::wstring title = m_date.empty() ? L"Today" : std::format(L"Today ({})", m_date);
    draw_text(title, 12.0f, 9.0f, W - 56.0f, 11.5f, ink, true);

    D2D1_COLOR_F badge_bg = blue;
    badge_bg.a = 0.14f;
    m_renderer->FillRoundedRect(D2D1::RectF(W - 48.0f, 10.0f, W - 11.0f, 26.0f), 5.0f, badge_bg);
    draw_right(L"DATA", W - 15.5f, 11.0f, 9.0f, blue, true);

    // Compact card body with Download, Upload, Combined
    m_renderer->FillRoundedRect(D2D1::RectF(10.0f, 32.0f, W - 10.0f, H - 10.0f), 8.0f, card_bg);

    draw_text(L"\u2193  Download", 20.0f, 38.0f, 100.0f, 11.5f, blue, false);
    draw_right(FormatMemory(m_today.download), W - 20.0f, 38.0f, 11.5f, ink, true);

    draw_text(L"\u2191  Upload", 20.0f, 59.0f, 100.0f, 11.5f, mint, false);
    draw_right(FormatMemory(m_today.upload), W - 20.0f, 59.0f, 11.5f, ink, true);

    m_renderer->DrawLine(D2D1::Point2F(20.0f, 80.5f), D2D1::Point2F(W - 20.0f, 80.5f), divider, 1.0f);

    draw_text(L"Combined", 20.0f, 84.5f, 100.0f, 11.5f, muted, false);
    draw_right(FormatMemory(m_today.Combined()), W - 20.0f, 84.5f, 11.5f, blue, true);

    // Outer border
    m_renderer->DrawRoundedRect(D2D1::RectF(0.5f, 0.5f, W - 0.5f, H - 0.5f), 10.0f, border, 1.0f);

    target->SetTransform(D2D1::Matrix3x2F::Identity());
    m_renderer->EndDraw();
}

} // namespace tmp
