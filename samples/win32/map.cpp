#include "drawing.hpp"

namespace lab {
namespace {

// These are floor stencils, not collision geometry. Every point on this
// prototype map is reachable by a single straight-line motion component.
void stencil(Painter& p, int x, int y, int w, int h, int style, const wchar_t* label) {
    constexpr Ink edge = 0xff334957;
    p.polygon({{x, y + 11}, {x + 11, y}, {x + w - 11, y}, {x + w, y + 11},
               {x + w, y + h - 11}, {x + w - 11, y + h}, {x + 11, y + h}, {x, y + h - 11}},
              0xff192b36, edge);
    p.stroke(x + 17, y + 1, x + w - 17, y + 1, 0xff455967, 2);
    const int mid = y + h / 2;
    if (style == 0) {
        for (int j = 0; j < 3; ++j) {
            const int a = x + 14 + 28 * j;
            p.box({a, y + 11, 21, h - 22}, 2, 0xff101d27, edge);
            for (int i = 0; i < 5; ++i) p.fill(a + 5, mid - 13 + 6 * i, 11, 2, edge);
        }
    } else if (style == 1) {
        for (int i = 0; i < 2; ++i) {
            const int cx = x + 37 + i * 51;
            p.dot(cx, mid, 21, 0xff13202b);
            p.ring(cx, mid, 21, edge, 2);
            p.ring(cx, mid, 16, edge);
            p.dot(cx, mid, 4, 0xff455b6a);
            for (const int d : {-1, 1}) {
                p.stroke(cx + 3 * d, mid + 3 * d, cx + 10 * d, mid + 10 * d, edge, 5);
                p.stroke(cx + 3 * d, mid - 3 * d, cx + 10 * d, mid - 10 * d, edge, 5);
            }
        }
    } else if (style == 2) {
        for (int row = 0; row < 2; ++row) {
            for (int col = 0; col < 3; ++col) {
                const int a = x + 14 + col * 32, b = mid - 30 + row * 32;
                p.box({a, b, 26, 26}, 2, 0xff223542, 0xff405666);
                p.stroke(a + 4, b + 4, a + 22, b + 22, 0xff405666);
                p.stroke(a + 22, b + 4, a + 4, b + 22, 0xff405666);
            }
        }
    } else {
        for (int j = 0; j < 3; ++j) {
            const int a = x + 15, b = mid - 22 + 17 * j;
            p.box({a, b, 74, 11}, 3, 0xff13202b, 0xff405666);
            p.fill(a + 7, b + 3, 3, 5, 0xff517183);
            p.fill(a + 64, b + 3, 4, 5, 0xff517183);
        }
    }
    p.text(x + w - 18, mid - 4, label, 20, 0xff78909e, mono_bold, right);
    for (int i = 0; i < 6; ++i) {
        p.stroke(x + w - 55 + i * 6, mid + 14, x + w - 51 + i * 6, mid + 9, 0xff4b606e, 2);
    }
}

void floor(Painter& p) {
    constexpr Ink slate = 0xff243945;
    constexpr Ink marking = 0xff405361;
    p.fill(0, 0, patrol::width, patrol::height, 0xff0d1821);
    for (int x = 0; x < 920; x += 20) {
        p.stroke(x, 0, x, 560, x % 100 ? 0xff14232e : 0xff1a2b36);
    }
    for (int y = 0; y < 560; y += 20) {
        p.stroke(0, y, 920, y, y % 100 ? 0xff14232e : 0xff1a2b36);
    }
    for (int x = 60; x < 920; x += 100) {
        for (int y = 80; y < 560; y += 100) {
            p.stroke(x - 3, y, x + 3, y, 0xff324552);
            p.stroke(x, y - 3, x, y + 3, 0xff324552);
        }
    }

    // Coordinate ticks and lane markings.
    for (int i = 0; i <= 43; ++i) {
        const int x = 30 + i * 20;
        const int d = i % 5 ? 3 : 8;
        p.stroke(x, 0, x, d, marking);
        p.stroke(x, 560, x, 560 - d, marking);
    }
    for (int i = 0; i <= 25; ++i) {
        const int y = 30 + i * 20;
        const int d = i % 5 ? 3 : 8;
        p.stroke(0, y, d, y, marking);
        p.stroke(920, y, 920 - d, y, marking);
    }
    for (const int x : {40, 492}) {
        for (const int y : {40, 306}) {
            const int w = 388, h = 209;
            p.polygon({{x, y + 14}, {x + 14, y}, {x + w - 14, y}, {x + w, y + 14},
                       {x + w, y + h - 14}, {x + w - 14, y + h}, {x + 14, y + h}, {x, y + h - 14}},
                      0x38223946, 0xff324755);
            for (const int a : {x + 25, x + w - 60}) {
                p.stroke(a, y, a + 35, y, marking, 3);
                p.stroke(a, y + h, a + 35, y + h, marking, 3);
            }
            for (int i = 0; i < 9; ++i) {
                p.stroke(x + w - 85 + i * 6, y + h - 11, x + w - 81 + i * 6, y + h - 16, marking, 2);
            }
        }
    }
    for (const int x : {40, 524}) {
        p.stroke(x, 270, x + 356, 270, slate);
        p.stroke(x, 290, x + 356, 290, slate);
        p.stroke(x, 280, x + 356, 280, marking, 1, true);
    }
    for (const int y : {32, 344}) {
        p.stroke(450, y, 450, y + 184, slate);
        p.stroke(470, y, 470, y + 184, slate);
        p.stroke(460, y, 460, y + 184, marking, 1, true);
    }
    p.dot(460, 280, 48, 0xff10202a);
    p.ring(460, 280, 48, 0xff354d5b);
    p.ring(460, 280, 40, 0xff243944, 5);
    p.ring(460, 280, 29, 0xff354d5b);
    p.text(460, 280, L"07", 23, 0xff546f7c, mono_bold, center);
    for (int n = 0; n < 12; ++n) {
        const auto angle = 3.14159265 * n / 6;
        p.dot(460 + static_cast<int>(std::round(40 * std::cos(angle))),
              280 + static_cast<int>(std::round(40 * std::sin(angle))), 2, 0xff506773);
    }
    stencil(p, 137, 119, 191, 68, 0, L"A1");
    stencil(p, 589, 111, 211, 68, 1, L"B2");
    stencil(p, 133, 365, 211, 80, 2, L"C3");
    stencil(p, 576, 379, 194, 66, 3, L"D4");
    p.text(27, 536, L"RLY-07    /    920 × 560", 14, 0xff66818f, mono);
    p.text(886, 536, L"N", 14, dim, mono_bold, center);
    p.polygon({{866, 526}, {872, 541}, {866, 538}, {860, 541}}, dim);
}

void route(Painter& p, std::size_t i, bool selected) {
    const auto& vertices = patrol::routes[i];
    const Ink tint = selected ? mint : 0xff618c99;
    for (std::size_t n = 0; n < vertices.size(); ++n) {
        const auto a = vertices[n], b = vertices[(n + 1) % vertices.size()];
        p.stroke(a.x, a.y, b.x, b.y, opacity(tint, selected ? 202 : 176), 1.5f, true);
    }
    for (auto v : vertices) {
        p.dot(v.x, v.y, 4, 0xff10202a);
        p.ring(v.x, v.y, 4, tint, 1.5f);
    }
}

void guard(Painter& p, const Lab& ui, std::size_t id) {
    const auto& sim = *ui.sim;
    const auto e = sim.guards()[id];
    const auto at = sim.entities().get<patrol::Position>(e).at;
    const auto& leg = sim.entities().get<patrol::Travel>(e);
    const auto& unit = sim.entities().get<patrol::Unit>(e);
    const bool assigned = unit.mode == patrol::Mode::respond || unit.mode == patrol::Mode::scan;
    const bool active = ui.selected == id;
    const Ink tint = assigned ? amber : (active ? mint : 0xff8bd8ef);
    const int x = at.x, y = at.y;
    if (unit.mode != patrol::Mode::scan) {
        if (unit.mode != patrol::Mode::patrol || (active && ui.routes)) {
            p.stroke(x, y, leg.to.x, leg.to.y, opacity(tint, 215), 2);
        }
        const auto angle = std::atan2(leg.to.y - y, leg.to.x - x);
        const auto state = p.g.Save();
        p.g.TranslateTransform(static_cast<float>(x), static_cast<float>(y));
        p.g.RotateTransform(static_cast<float>(angle * 180 / 3.14159265));
        Gdiplus::LinearGradientBrush beam(Point{4, 0}, Point{89, 0},
            Gdiplus::Color(opacity(tint, 92)), Gdiplus::Color(opacity(tint, 6)));
        p.g.FillPie(&beam, -88, -88, 176, 176, -29.0f, 58.0f);
        Gdiplus::Pen arc{Gdiplus::Color(opacity(tint, 80))};
        p.g.DrawArc(&arc, -88, -88, 176, 176, -29.0f, 58.0f);
        p.stroke(6, 0, 77, 43, opacity(tint, 72));
        p.stroke(6, 0, 77, -43, opacity(tint, 72));
        p.g.Restore(state);
    }
    if (active) {
        p.dot(x, y, 25, opacity(tint, 24));
        p.ring(x, y, 21, opacity(tint, 160), 1.4f);
    }
    p.dot(x, y, 14, dark);
    p.ring(x, y, 13, tint, 2);
    p.dot(x, y, 10, tint);
    const auto state = p.g.Save();
    p.g.TranslateTransform(static_cast<float>(x), static_cast<float>(y));
    const double angle = std::atan2(leg.to.y - leg.from.y, leg.to.x - leg.from.x);
    p.g.RotateTransform(static_cast<float>(angle * 180 / 3.14159265));
    p.polygon({{7, 0}, {-5, -6}, {-2, 0}, {-5, 6}}, dark);
    p.g.Restore(state);
    const int cx = std::clamp(x, 33, patrol::width - 33);
    const int cy = y > 47 ? y - 36 : y + 36;
    p.box({cx - 25, cy - 11, 50, 22}, 4, 0xee0a141b, opacity(tint, 104));
    p.text(cx, cy, callsign(id), 15, tint, mono_bold, center);
}

} // namespace

void draw_map(Painter& p, const Lab& ui) {
    const auto saved = p.g.Save();
    p.g.TranslateTransform(static_cast<float>(map_area.x), static_cast<float>(map_area.y));
    p.g.SetClip(Gdiplus::Rect(0, 0, patrol::width, patrol::height));
    floor(p);
    if (ui.routes) {
        for (std::size_t i = 0; i < patrol::unit_count; ++i) route(p, i, ui.selected == i);
    }
    const auto marker = ui.sim->beacon();
    if (const auto* pos = ui.sim->entities().try_get<patrol::Position>(marker)) {
        const auto [x, y] = pos->at;
        const int phase = static_cast<int>(ui.sim->stats().ticks % 48);
        p.dot(x, y, 28, opacity(amber, 25));
        p.ring(x, y, 20 + phase, opacity(amber, 180 - 3 * phase), 1.5f);
        p.ring(x, y, 18, opacity(amber, 190), 1.5f);
        p.polygon({{x, y - 10}, {x + 10, y}, {x, y + 10}, {x - 10, y}}, amber);
        p.dot(x, y, 3, dark);
    }
    for (std::size_t i = 0; i < patrol::unit_count; ++i) {
        if (i != ui.selected) guard(p, ui, i);
    }
    guard(p, ui, ui.selected);
    p.g.Restore(saved);
    p.box(map_area, 3, 0, 0xff30414e);
}

} // namespace lab
