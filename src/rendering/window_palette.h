#pragma once
#include "rendering/d2d_renderer.h"
#include "rendering/theme.h"

namespace tmp {

class WindowPalette {
public:
    bool IsDark() const { return m_dark; }
    void SetDark(bool dark) { m_dark = dark; }

    void RefreshContrast() {
        HIGHCONTRASTW settings{sizeof(settings)};
        m_high_contrast = SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(settings), &settings, 0) &&
            (settings.dwFlags & HCF_HIGHCONTRASTON);
    }
    bool IsHighContrast() const { return m_high_contrast; }

    D2D1_COLOR_F Background() const { if (m_high_contrast) return SystemColor(COLOR_WINDOW); return Color(0x171D29, 0xFFFDFA); }
    D2D1_COLOR_F Accent() const { if (m_high_contrast) return SystemColor(COLOR_WINDOWTEXT); return Color(0xFF9E49, 0xA64A13); }
    D2D1_COLOR_F OnAccent() const { if (m_high_contrast) return SystemColor(COLOR_HIGHLIGHTTEXT); return D2D1::ColorF(0x26150C); }
    D2D1_COLOR_F Selection() const { if (m_high_contrast) return SystemColor(COLOR_HIGHLIGHT); return D2D1::ColorF(0xFFAD63); }
    D2D1_COLOR_F Text() const { if (m_high_contrast) return SystemColor(COLOR_WINDOWTEXT); return Color(0xF1F5FC, 0x241B15); }
    D2D1_COLOR_F MutedText() const { if (m_high_contrast) return SystemColor(COLOR_WINDOWTEXT); return Color(0xA8B5C8, 0x675748); }
    D2D1_COLOR_F Field() const { if (m_high_contrast) return SystemColor(COLOR_WINDOW); return Color(0x161C27, 0xFFFAF4); }

    void DrawBackground(D2DRenderer& renderer, D2D1_RECT_F rect, float radius = 0) const {
        if (m_high_contrast) {
            renderer.FillRoundedRect(rect, radius, Background());
            return;
        }
        renderer.FillGradientRoundedRect(rect, radius, Background(), Color(0x0F131B, 0xFCEBD9));
    }

    void DrawRail(D2DRenderer& renderer, D2D1_RECT_F rect, float radius) const {
        if (m_high_contrast) {
            DrawControl(renderer, rect, radius, false, false);
            return;
        }
        renderer.FillGradientRoundedRect(rect, radius, Color(0x1B2230, 0xFFFCF8), Color(0x111620, 0xF9E3CD));
        renderer.DrawRoundedRect(rect, radius, Color(0x374355, 0xEDD0B2));
    }

    void DrawCard(D2DRenderer& renderer, D2D1_RECT_F rect, float radius, bool highlighted = false) const {
        if (m_high_contrast) {
            DrawControl(renderer, rect, radius, false, false);
            return;
        }
        DrawRaised(renderer, rect, radius,
            highlighted ? Color(0x2B2E36, 0xFFF9F0) : Color(0x242B38, 0xFFFFFF),
            highlighted ? Color(0x252831, 0xFFEDDB) : Color(0x1D232F, 0xFFFAF4),
            highlighted ? Color(0xA36638, 0xE8A878) : Color(0x465165, 0xEAC3A2));
    }

    void DrawControl(D2DRenderer& renderer, D2D1_RECT_F rect, float radius,
                     bool selected, bool hover, bool enabled = true) const {
        if (m_high_contrast) {
            renderer.FillRoundedRect(rect, radius, selected && enabled ? Selection() : Field());
            renderer.DrawRoundedRect(rect, radius, SystemColor(enabled ? COLOR_WINDOWTEXT : COLOR_GRAYTEXT), hover ? 2.0f : 1.0f);
            return;
        }
        if (selected && enabled) {
            DrawRaised(renderer, rect, radius, D2D1::ColorF(hover ? 0xFFD29D : 0xFFBD77),
                       D2D1::ColorF(hover ? 0xFF9846 : 0xF47A25), D2D1::ColorF(0xE98134));
            return;
        }
        const auto top = hover ? Color(0x343E4F, 0xFFF8EE) : Color(0x2B3444, 0xFFFFFF);
        const auto bottom = hover ? Color(0x292F3D, 0xFCE1C7) : Color(0x212834, 0xFFF1E4);
        const auto edge = hover ? Color(0x7F624D, 0xDCA472) : Color(0x4A566A, 0xDDC3AA);
        if (enabled) DrawRaised(renderer, rect, radius, top, bottom, edge);
        else {
            renderer.FillRoundedRect(rect, radius, Field());
            renderer.DrawRoundedRect(rect, radius, Color(0x343D4D, 0xE6D6C8));
        }
    }

    D2D1_COLOR_F Surface(unsigned rgb) const {
        if (m_high_contrast) return Field();
        const D2D1_COLOR_F color = D2D1::ColorF(rgb);
        if (m_dark) return LerpColor(color, Field(), 0.30f);
        // Red and green surfaces carry status meaning in the details and warnings.
        if (color.r > color.b + 0.10f) return D2D1::ColorF(0xFDE9E5);
        if (color.g > color.r + 0.06f && color.g > color.b) return D2D1::ColorF(0xE6F2E8);
        const float depth = (std::min)(1.0f, color.b * 3.0f);
        return LerpColor(D2D1::ColorF(0xFFFAF4), D2D1::ColorF(0xE8C9AB), 0.10f + 0.43f * depth);
    }

    D2D1_COLOR_F Border(unsigned rgb) const {
        if (m_high_contrast) return Text();
        const D2D1_COLOR_F color = D2D1::ColorF(rgb);
        if (m_dark) return LerpColor(color, D2D1::ColorF(0x566171), 0.32f);
        if (color.r > color.b + 0.10f) return D2D1::ColorF(0xD98178);
        return LerpColor(D2D1::ColorF(0xEFDBCA), D2D1::ColorF(0xBD895E), color.b * 0.45f);
    }

    D2D1_COLOR_F Ink(unsigned rgb) const { return Ink(D2D1::ColorF(rgb)); }
    D2D1_COLOR_F Ink(D2D1_COLOR_F color) const {
        if (m_high_contrast) return Text();
        if (m_dark) return color;
        const float brightest = (std::max)({color.r, color.g, color.b});
        const float darkest = (std::min)({color.r, color.g, color.b});
        const auto neutral = LerpColor(D2D1::ColorF(0x645748), D2D1::ColorF(0x241B15), brightest);
        const float accent = (std::min)(1.0f, (brightest - darkest) * 2.0f);
        const auto shade = LerpColor(neutral, LerpColor(D2D1::ColorF(0x10223B), color, 0.40f), accent);
        return D2D1::ColorF(shade.r, shade.g, shade.b, color.a);
    }

private:
    static D2D1_COLOR_F SystemColor(int color) {
        const COLORREF rgb = GetSysColor(color);
        return D2D1::ColorF(GetRValue(rgb) / 255.0f, GetGValue(rgb) / 255.0f, GetBValue(rgb) / 255.0f);
    }
    D2D1_COLOR_F Color(unsigned dark, unsigned light) const { return D2D1::ColorF(m_dark ? dark : light); }

    void DrawRaised(D2DRenderer& renderer, D2D1_RECT_F rect, float radius,
                    D2D1_COLOR_F top, D2D1_COLOR_F bottom, D2D1_COLOR_F edge) const {
        auto shadow = Color(0x080A0E, 0x754119);
        shadow.a = m_dark ? 0.55f : 0.18f;
        renderer.FillRoundedRect(D2D1::RectF(rect.left, rect.top + 2, rect.right, rect.bottom + 2), radius, shadow);
        renderer.FillGradientRoundedRect(rect, radius, top, bottom);
        renderer.DrawRoundedRect(rect, radius, edge);
    }
    bool m_dark = true;
    bool m_high_contrast = false;
};

} // namespace tmp
