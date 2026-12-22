#pragma once

#include "sentinel/render/gl.hpp"
#include <glad/gl.h>

namespace sentinel::gfx::detail {
using Vertex=StreamVertex;

class Mesh {
public:
    Mesh() = default;
    ~Mesh();
    Mesh(const Mesh&) = delete;
    Mesh& operator=(const Mesh&) = delete;
    void initialize(Shape shape);
    void upload(std::span<const Instance> instances);
    void stream(const Frame& frame);
    void attach(const BoundMesh& mesh);
    void draw(DrawStats& stats) const;
private:
    GLuint vao_{}, vertex_{}, index_{}, instance_{};
    GLsizei elements_{}, count_{};
};
} // namespace sentinel::gfx::detail
