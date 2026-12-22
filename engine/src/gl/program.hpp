#pragma once

#include <glad/gl.h>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>

namespace sentinel::gfx::detail {
inline void validate(const char* step) {
    const auto error = glGetError();
    if (error != GL_NO_ERROR) throw std::runtime_error(std::string(step) + " GL error " + std::to_string(error));
}

struct Shader {
    GLuint name;
    Shader(GLenum type, std::string_view text) : name(glCreateShader(type)) {
        const GLchar* source = text.data();
        const auto size = static_cast<GLint>(text.size());
        glShaderSource(name,1,&source,&size);
        glCompileShader(name);
        GLint ok{};
        glGetShaderiv(name,GL_COMPILE_STATUS,&ok);
        if (!ok) {
            char message[4096]{};
            glGetShaderInfoLog(name,sizeof(message),nullptr,message);
            glDeleteShader(name);
            throw std::runtime_error(std::string("GLSL compile failed: ") + message);
        }
    }
    ~Shader() { glDeleteShader(name); }
    Shader(const Shader&) = delete;
    Shader& operator=(const Shader&) = delete;
};

class Program {
public:
    Program(std::string_view vs, std::string_view fs) {
        Shader vertex(GL_VERTEX_SHADER,vs), fragment(GL_FRAGMENT_SHADER,fs);
        id_ = glCreateProgram();
        glAttachShader(id_,vertex.name);
        glAttachShader(id_,fragment.name);
        glLinkProgram(id_);
        GLint ok{};
        glGetProgramiv(id_,GL_LINK_STATUS,&ok);
        if (!ok) {
            char message[4096]{};
            glGetProgramInfoLog(id_,sizeof(message),nullptr,message);
            glDeleteProgram(id_);
            throw std::runtime_error(std::string("GLSL link failed: ") + message);
        }
    }
    ~Program() { glDeleteProgram(id_); }
    Program(const Program&) = delete;
    Program& operator=(const Program&) = delete;
    void bind() const noexcept { glUseProgram(id_); }
    GLint location(const std::string& name) {
        const auto it = locations_.find(name);
        if (it != locations_.end()) return it->second;
        GLint value = glGetUniformLocation(id_,name.c_str());
        if (value < 0) throw std::runtime_error("missing active uniform " + name);
        locations_.emplace(name,value);
        return value;
    }
    void require(const char* name, GLenum type, GLint capacity = 1) {
        GLuint index{};
        glGetUniformIndices(id_,1,&name,&index);
        if (index == GL_INVALID_INDEX) throw std::runtime_error(std::string("missing uniform ") + name);
        GLint actual{}, size{};
        glGetActiveUniformsiv(id_,1,&index,GL_UNIFORM_TYPE,&actual);
        glGetActiveUniformsiv(id_,1,&index,GL_UNIFORM_SIZE,&size);
        if (static_cast<GLenum>(actual) != type || size < capacity) {
            throw std::runtime_error(std::string("uniform type or array size mismatch: ") + name);
        }
        location(name);
    }
private:
    GLuint id_{};
    std::unordered_map<std::string,GLint> locations_;
};

template<auto Create, auto Remove>
struct Object {
    GLuint id{};
    Object() { Create(1,&id); }
    ~Object() { Remove(1,&id); }
    Object(const Object&) = delete;
    Object& operator=(const Object&) = delete;
    operator GLuint() const { return id; }
};

// GLAD function entry points are loaded at runtime, hence the lambdas.
using Texture = Object<[](int n,GLuint* p){glGenTextures(n,p);},[](int n,GLuint* p){glDeleteTextures(n,p);}>;
using Fbo = Object<[](int n,GLuint* p){glGenFramebuffers(n,p);},[](int n,GLuint* p){glDeleteFramebuffers(n,p);}>;
using Renderbuffer = Object<[](int n,GLuint* p){glGenRenderbuffers(n,p);},[](int n,GLuint* p){glDeleteRenderbuffers(n,p);}>;
using Array = Object<[](int n,GLuint* p){glGenVertexArrays(n,p);},[](int n,GLuint* p){glDeleteVertexArrays(n,p);}>;
using Buffer = Object<[](int n,GLuint* p){glGenBuffers(n,p);},[](int n,GLuint* p){glDeleteBuffers(n,p);}>;
} // namespace sentinel::gfx::detail
