#pragma once
#include "stage.hpp"

namespace relay {
using sentinel::gfx::vec2;
using sentinel::gfx::vec4;

struct Diagnostic {
    bool paused{}, debug{}, inspector{};
    ai::AgentId selected{1};
    sentinel::gfx::View view{sentinel::gfx::View::lit};
    int fps{};
    sentinel::gfx::DrawStats draws{};
    sentinel::assets::Statistics assets{};
    enum class State { normal, loading, published, failed } state{State::normal};
};

class Hud {
public:
    static constexpr int atlas_size = 1536;
    Hud();
    [[nodiscard]] const auto& pixels() const { return pixels_; }
    const sentinel::gfx::Overlay& compose(const Game& game, const sentinel::gfx::Frame& frame,
                                          const Diagnostic& info, float aspect);
private:
    struct Glyph { vec2 uv0{}, uv1{}; float width{}, height{}; };
    void text(vec2 p, float size, std::wstring_view word, vec4 tint, float anchor = 0);
    void debug(const Game& game, const sentinel::gfx::Frame& frame, const Diagnostic& info);
    void inspector(const Game& game, const sentinel::gfx::Frame& frame, const Diagnostic& info);
    void key(float x, float width, const wchar_t* name, const wchar_t* action);
    std::vector<std::uint8_t> pixels_;
    std::unordered_map<wchar_t,Glyph> glyphs_;
    sentinel::gfx::Overlay ui_;
};
} // namespace relay
