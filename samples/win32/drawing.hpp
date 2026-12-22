#pragma once

#include "lab.hpp"

#include <cmath>
#include <map>
#include <string>

namespace lab {

using Ink = Gdiplus::ARGB;
using Point = Gdiplus::Point;
using Text = std::wstring;
constexpr Ink bg = 0xff0c1118, panel = 0xff141c26, line = 0xff273441;
constexpr Ink bright = 0xfff1f5f9, normal = 0xffbac9d6, dim = 0xff889daf;
constexpr Ink mint = 0xff63e6c2, amber = 0xffffb857, ice = 0xff8bbdf7, dark = 0xff0b161c;

enum Face { regular, bold, mono, mono_bold, logo };
enum Align { left, center, right };

inline Ink opacity(Ink color, int alpha) {
    return (color & 0x00ffffffu) | (static_cast<Ink>(alpha) << 24);
}
inline Text number(std::uint64_t value, std::size_t digits = 0) {
    auto str = std::to_wstring(value);
    if (str.size() < digits) str.insert(0, digits - str.size(), L'0');
    return str;
}
inline Text callsign(std::size_t id) { return L"S-" + number(id + 1, 2); }

class Painter {
public:
    explicit Painter(Gdiplus::Bitmap& image) : g(&image) {
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
        g.SetPageUnit(Gdiplus::UnitPixel);
        g.ScaleTransform(static_cast<float>(image.GetWidth()) / screen_w,
                         static_cast<float>(image.GetHeight()) / screen_h);
        g.Clear(Gdiplus::Color(bg));
    }

    void fill(int x, int y, int w, int h, Ink color) {
        Gdiplus::SolidBrush brush{Gdiplus::Color(color)};
        g.FillRectangle(&brush, x, y, w, h);
    }
    void stroke(int x1, int y1, int x2, int y2, Ink color, float thickness = 1, bool dash = false) {
        Gdiplus::Pen pen{Gdiplus::Color(color), thickness};
        if (dash) {
            constexpr float pattern[]{4, 4};
            pen.SetDashPattern(pattern, 2);
        }
        g.DrawLine(&pen, x1, y1, x2, y2);
    }
    void dot(int x, int y, int r, Ink color) {
        Gdiplus::SolidBrush brush{Gdiplus::Color(color)};
        g.FillEllipse(&brush, x - r, y - r, r * 2, r * 2);
    }
    void ring(int x, int y, int r, Ink color, float thickness = 1) {
        Gdiplus::Pen pen{Gdiplus::Color(color), thickness};
        g.DrawEllipse(&pen, x - r, y - r, r * 2, r * 2);
    }
    void polygon(std::initializer_list<Point> points, Ink color, Ink edge = 0) {
        Gdiplus::SolidBrush brush{Gdiplus::Color(color)};
        const auto n = static_cast<int>(points.size());
        g.FillPolygon(&brush, points.begin(), n);
        if (edge) {
            Gdiplus::Pen pen{Gdiplus::Color(edge)};
            g.DrawPolygon(&pen, points.begin(), n);
        }
    }
    void box(Box b, int radius, Ink color, Ink edge = 0) {
        Gdiplus::GraphicsPath path;
        const int d = radius * 2;
        path.AddArc(b.x, b.y, d, d, 180, 90);
        path.AddArc(b.x + b.w - d, b.y, d, d, 270, 90);
        path.AddArc(b.x + b.w - d, b.y + b.h - d, d, d, 0, 90);
        path.AddArc(b.x, b.y + b.h - d, d, d, 90, 90);
        path.CloseFigure();
        Gdiplus::SolidBrush brush{Gdiplus::Color(color)};
        g.FillPath(&brush, &path);
        if (edge) {
            Gdiplus::Pen pen{Gdiplus::Color(edge)};
            g.DrawPath(&pen, &path);
        }
    }
    void text(int x, int y, const Text& str, int size, Ink color, Face face = regular, Align align = left) {
        const auto key = size * 10 + static_cast<int>(face);
        auto& font = fonts_[key];
        if (!font) {
            const bool heavy = face == bold || face == mono_bold || face == logo;
            const auto* name = (face == mono || face == mono_bold) ? L"Consolas" :
                               (face == logo ? L"Segoe UI" : L"Microsoft YaHei UI");
            font = std::make_unique<Gdiplus::Font>(name, static_cast<float>(size),
                heavy ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            if (font->GetLastStatus() != Gdiplus::Ok) {
                font = std::make_unique<Gdiplus::Font>(Gdiplus::FontFamily::GenericSansSerif(),
                    static_cast<float>(size), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            }
        }
        Gdiplus::StringFormat format(Gdiplus::StringFormat::GenericTypographic());
        format.SetAlignment(align == left ? Gdiplus::StringAlignmentNear :
            (align == center ? Gdiplus::StringAlignmentCenter : Gdiplus::StringAlignmentFar));
        format.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        Gdiplus::SolidBrush brush{Gdiplus::Color(color)};
        g.DrawString(str.c_str(), static_cast<int>(str.size()), font.get(),
                     Gdiplus::PointF(static_cast<float>(x), static_cast<float>(y)), &format, &brush);
    }

    Gdiplus::Graphics g;
private:
    std::map<int, std::unique_ptr<Gdiplus::Font>> fonts_;
};

void draw_map(Painter& p, const Lab& ui);

} // namespace lab
