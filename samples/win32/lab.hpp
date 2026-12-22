#pragma once

#include "patrol.hpp"

#include <Windows.h>
#include <objidl.h>
#include <gdiplus.h>

namespace lab {

constexpr int screen_w = 1440;
constexpr int screen_h = 900;

struct Box {
    int x, y, w, h;
    [[nodiscard]] bool contains(int px, int py) const {
        return px >= x && px < x + w && py >= y && py < y + h;
    }
};

constexpr Box map_area{48, 174, patrol::width, patrol::height};
constexpr Box play{523, 20, 108, 42};
constexpr Box step{641, 20, 104, 42};
constexpr Box reset{755, 20, 104, 42};
constexpr Box speed{869, 20, 84, 42};
constexpr Box paths{676, 121, 110, 36};
constexpr Box ping{798, 121, 170, 36};
constexpr Box tab(int i) { return {1036 + i * 91, 174, 83, 40}; }

struct Lab {
    std::unique_ptr<patrol::Sandbox> sim = std::make_unique<patrol::Sandbox>();
    std::size_t selected{};
    bool paused{};
    bool routes{true};
    int speed_index{};
    int mouse_x{-1}, mouse_y{-1};
    bool follow_signal{};

    [[nodiscard]] bool hover(Box box) const { return box.contains(mouse_x, mouse_y); }
    [[nodiscard]] int tab_under_cursor() const;
    [[nodiscard]] bool over_control() const;
    bool click(int x, int y);
    bool key(unsigned key);
    void advance(std::chrono::nanoseconds dt);
    void render(Gdiplus::Bitmap& bitmap) const;
    void sync_selection();
};

} // namespace lab
