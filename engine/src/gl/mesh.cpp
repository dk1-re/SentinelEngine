#include "mesh.hpp"

#include <cmath>
#include <numbers>

namespace sentinel::gfx {
void Frame::clear() {
    for (auto& group : groups) group.clear();
    lights.clear();
    cones.clear();
    vertices.clear();
    indices.clear();
    skin.geometry.reset();
    skin.palette.clear();
    for (auto& batch:skin.groups) batch.clear();
}
void Frame::submit(Shape shape, const Instance& item) { groups.at(static_cast<std::size_t>(shape)).push_back(item); }
void Frame::illuminate(vec3 p, float reach, vec3 tint) {
    if (reach <= 0) throw std::invalid_argument("light radius must be positive");
    lights.push_back({vec4(p, reach), vec4(tint, 1)});
}
vec2 Frame::project(vec3 point, vec2 screen) const {
    const auto p = camera * vec4(point, 1);
    return (vec2(p.x, -p.y) / p.w * 0.5f + 0.5f) * screen;
}

void Overlay::triangle(vec2 a, vec2 b, vec2 c, vec4 color) {
    vertices.push_back({a,{},color});
    vertices.push_back({b,{},color});
    vertices.push_back({c,{},color});
}
void Overlay::line(vec2 a, vec2 b, float width, vec4 color) {
    const auto v = b - a;
    if (glm::dot(v,v) < 0.0001f) return;
    const auto n = glm::normalize(vec2(-v.y,v.x)) * (width * 0.5f);
    triangle(a - n, a + n, b + n, color);
    triangle(a - n, b + n, b - n, color);
}
void Overlay::quad(vec2 p, vec2 size_px, vec4 color, vec2 uv0, vec2 uv1) {
    const auto q = p + size_px;
    const UiVertex a{p,uv0,color}, b{{q.x,p.y},{uv1.x,uv0.y},color};
    const UiVertex c{q,uv1,color}, d{{p.x,q.y},{uv0.x,uv1.y},color};
    vertices.insert(vertices.end(), {a,b,c,a,c,d});
}
} // namespace sentinel::gfx

namespace sentinel::gfx::detail {
namespace {
struct Geometry {
    std::vector<Vertex> vertices;
    std::vector<GLuint> indices;
    GLuint add(vec3 p, vec3 normal, vec2 uv = {}) {
        vertices.push_back({p, normal, uv});
        return static_cast<GLuint>(vertices.size() - 1);
    }
    void tri(GLuint a, GLuint b, GLuint c) { indices.insert(indices.end(), {a,b,c}); }

    void face(vec3 u, vec3 v) {
        const auto n = glm::cross(u,v);
        const auto a = add((n-u-v)*0.5f,n,{0,0});
        const auto b = add((n+u-v)*0.5f,n,{1,0});
        const auto c = add((n+u+v)*0.5f,n,{1,1});
        const auto d = add((n-u+v)*0.5f,n,{0,1});
        tri(a,b,c);
        tri(a,c,d);
    }
    void cube() {
        constexpr vec3 x{1,0,0}, y{0,1,0}, z{0,0,1};
        face(x,y); face(-x,y); face(z,y); face(-z,y); face(x,z); face(x,-z);
    }
    void round(bool sphere) {
        constexpr int slices = 24;
        const int rings = sphere ? 12 : 1;
        constexpr float pi = std::numbers::pi_v<float>;
        for (int j = 0; j <= rings; ++j) {
            const float v = static_cast<float>(j) / static_cast<float>(rings);
            const float h = sphere ? std::sin((v-0.5f)*pi) : v*2-1;
            const float radius = sphere ? std::cos((v-0.5f)*pi) : 1.0f;
            for (int i = 0; i <= slices; ++i) {
                const float u = static_cast<float>(i) / slices;
                vec3 side{std::cos(u*2*pi),0,std::sin(u*2*pi)};
                const auto p = side*radius + vec3(0,h,0);
                const auto k = add(p*0.5f, sphere ? p : side, {u,v});
                if (j && i) {
                    const auto a = k - slices - 2;
                    tri(a, k-1, k);
                    tri(a, k, a+1);
                }
            }
        }
        if (sphere) return;
        for (float sign : {-1.0f,1.0f}) {
            vec3 n{0,sign,0};
            auto center = add(n*0.5f,n,{0.5f,0.5f});
            for (int i = 0; i <= slices; ++i) {
                const float a = static_cast<float>(i) * (2*pi / slices);
                const vec3 p{std::cos(a)*0.5f,sign*0.5f,std::sin(a)*0.5f};
                auto k = add(p,n,{p.x+0.5f,p.z+0.5f});
                if (i) {
                    if (sign > 0) tri(center,k,k-1);
                    else tri(center,k-1,k);
                }
            }
        }
    }
};
} // namespace

Mesh::~Mesh() {
    glDeleteBuffers(1,&instance_);
    glDeleteBuffers(1,&index_);
    glDeleteBuffers(1,&vertex_);
    glDeleteVertexArrays(1,&vao_);
}

void Mesh::initialize(Shape shape) {
    Geometry g;
    if (shape == Shape::box) g.cube();
    else g.round(shape == Shape::sphere);
    elements_ = static_cast<GLsizei>(g.indices.size());
    glGenVertexArrays(1,&vao_);
    glBindVertexArray(vao_);
    glGenBuffers(1,&vertex_);
    glBindBuffer(GL_ARRAY_BUFFER,vertex_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(g.vertices.size()*sizeof(Vertex)), g.vertices.data(), GL_STATIC_DRAW);
    const auto attrib = [](GLuint index, GLint size, GLsizei stride, std::size_t offset) {
        glEnableVertexAttribArray(index);
        glVertexAttribPointer(index, size, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<const void*>(offset));
    };
    attrib(0,3,sizeof(Vertex),offsetof(Vertex,position));
    attrib(1,3,sizeof(Vertex),offsetof(Vertex,normal));
    attrib(2,2,sizeof(Vertex),offsetof(Vertex,texcoord));
    attrib(9,4,sizeof(Vertex),offsetof(Vertex,paint));
    attrib(10,2,sizeof(Vertex),offsetof(Vertex,brdf));
    glGenBuffers(1,&index_);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,index_);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(g.indices.size()*sizeof(GLuint)), g.indices.data(), GL_STATIC_DRAW);
    glGenBuffers(1,&instance_);
    glBindBuffer(GL_ARRAY_BUFFER,instance_);
    for (GLuint i = 0; i < 4; ++i) attrib(i+3,4,sizeof(Instance),offsetof(Instance,model)+sizeof(vec4)*i);
    attrib(7,4,sizeof(Instance),offsetof(Instance,tint));
    attrib(8,4,sizeof(Instance),offsetof(Instance,surface));
    for (GLuint i = 3; i <= 8; ++i) glVertexAttribDivisor(i,1);
    glBindVertexArray(0);
}

void Mesh::upload(std::span<const Instance> batch) {
    count_ = static_cast<GLsizei>(batch.size());
    if (!count_) return;
    glBindBuffer(GL_ARRAY_BUFFER,instance_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(batch.size_bytes()),batch.data(),GL_STREAM_DRAW);
}

void Mesh::stream(const Frame& frame) {
    count_=0;
    if (frame.indices.empty()) return;
    if (frame.indices.size()%3 || frame.indices.size()>2000000 || frame.vertices.size()>1000000)
        throw std::invalid_argument("invalid dynamic geometry");
    for (auto i:frame.indices) if (i>=frame.vertices.size()) throw std::invalid_argument("bad vertex index");
    if (!vao_) initialize(Shape::box);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER,vertex_);
    glBufferData(GL_ARRAY_BUFFER,GLsizeiptr(frame.vertices.size()*sizeof(Vertex)),frame.vertices.data(),GL_STREAM_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,index_);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER,GLsizeiptr(frame.indices.size()*sizeof(GLuint)),frame.indices.data(),GL_STREAM_DRAW);
    elements_=GLsizei(frame.indices.size());
    const Instance one{mat4(1),vec4(1),vec4(0,0,-1,0)};
    upload({&one,1});
    glBindVertexArray(0);
}

void Mesh::attach(const BoundMesh& mesh) {
    if (!vao_) initialize(Shape::box);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER,vertex_);
    glBufferData(GL_ARRAY_BUFFER,GLsizeiptr(mesh.points.size()*sizeof(BoundVertex)),mesh.points.data(),GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,index_);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER,GLsizeiptr(mesh.indices.size()*sizeof(GLuint)),mesh.indices.data(),GL_STATIC_DRAW);
    elements_=GLsizei(mesh.indices.size());
    const auto bind=[](GLuint attr,GLint count,std::size_t offset) {
        glEnableVertexAttribArray(attr);
        glVertexAttribPointer(attr,count,GL_FLOAT,GL_FALSE,sizeof(BoundVertex),reinterpret_cast<void*>(offset));
    };
    bind(0,3,offsetof(BoundVertex,position));
    bind(1,3,offsetof(BoundVertex,normal));
    bind(2,1,offsetof(BoundVertex,material));
    glDisableVertexAttribArray(9);
    bind(10,2,offsetof(BoundVertex,brdf));
    bind(11,4,offsetof(BoundVertex,joints));
    bind(12,4,offsetof(BoundVertex,weights));
    glBindVertexArray(0);
}

void Mesh::draw(DrawStats& stats) const {
    if (!count_) return;
    glBindVertexArray(vao_);
    glDrawElementsInstanced(GL_TRIANGLES,elements_,GL_UNSIGNED_INT,nullptr,count_);
    ++stats.calls;
    stats.indexed_triangles += static_cast<unsigned>(elements_/3) * static_cast<unsigned>(count_);
}
} // namespace sentinel::gfx::detail
