#include "mesh.hpp"
#include "program.hpp"
#include "metrics.hpp"
#include "skin.hpp"

#include <glm/gtc/type_ptr.hpp>
#include <algorithm>

namespace sentinel::gfx {
using namespace detail;
namespace {
constexpr int shadow_size = 2048;
constexpr std::size_t light_limit = 16, cone_limit = 8;

constexpr auto depth_vs = R"(#version 330 core
layout(location=0) in vec3 position;
layout(location=3) in mat4 model;
layout(location=8) in vec4 surface;
layout(location=11) in vec4 joints;
layout(location=12) in vec4 weights;
uniform samplerBuffer poseTable;
uniform mat4 sunVP;
void main(){
    vec4 p=vec4(position,1);
    if (surface.z < -1.5) {
        mat4 skin=mat4(0);
        for(int i=0;i<4;++i) if (weights[i]>0) {
            int j=int(surface.x)+int(joints[i])*4;
            skin+=weights[i]*mat4(texelFetch(poseTable,j),texelFetch(poseTable,j+1),
                                 texelFetch(poseTable,j+2),texelFetch(poseTable,j+3));
        }
        p=vec4((skin*p).xyz,1);
    }
    gl_Position=sunVP*model*p;
})";

constexpr auto depth_fs = R"(#version 330 core
void main(){})";

constexpr auto fullscreen = R"(#version 330 core
out vec2 uv;
void main() {
    uv=vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    gl_Position=vec4(uv*2.0-1.0,0.0,1.0);
})";

constexpr auto ui_vs = R"(#version 330 core
layout(location=0) in vec2 xy;
layout(location=1) in vec2 coord;
layout(location=2) in vec4 tint;
uniform vec2 screen;
out vec2 uv;
out vec4 color;
void main() {
    uv=coord; color=tint;
    gl_Position=vec4(xy*vec2(2,-2)/screen+vec2(-1,1),0,1);
})";
constexpr auto ui_fs = R"(#version 330 core
in vec2 uv;
in vec4 color;
uniform sampler2D atlas;
out vec4 frag;
void main() { frag=vec4(color.rgb,color.a*texture(atlas,uv).r); })";

void bind(int slot, GLuint id) {
    glActiveTexture(GL_TEXTURE0+slot);
    glBindTexture(GL_TEXTURE_2D,id);
}
void sampling(GLint filter, GLint wrap = GL_CLAMP_TO_EDGE) {
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,filter);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,filter);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,wrap);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,wrap);
}
void complete(const char* pass) {
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        throw std::runtime_error(std::string("incomplete framebuffer: ") + pass);
    }
}

struct Targets {
    Fbo scene, resolve;
    Renderbuffer color, depth;
    Texture hdr;
    int width, height, samples;
    Targets(int w, int h) : width(w), height(h) {
        GLint max_samples{};
        glGetIntegerv(GL_MAX_SAMPLES,&max_samples);
        samples = std::clamp(max_samples,1,4);
        glBindFramebuffer(GL_FRAMEBUFFER,scene);
        glBindRenderbuffer(GL_RENDERBUFFER,color);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER,samples,GL_RGBA16F,w,h);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_RENDERBUFFER,color);
        glBindRenderbuffer(GL_RENDERBUFFER,depth);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER,samples,GL_DEPTH_COMPONENT24,w,h);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,depth);
        complete("MSAA");
        glBindFramebuffer(GL_FRAMEBUFFER,resolve);
        bind(0,hdr);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA16F,w,h,0,GL_RGBA,GL_FLOAT,nullptr);
        sampling(GL_LINEAR);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,hdr,0);
        complete("HDR");
        glBindFramebuffer(GL_FRAMEBUFFER,0);
        validate("resize");
    }
};
} // namespace

struct Pipeline::Data {
    Program main, post;
    Texture paint;
    explicit Data(const Sources& s) : main(s.vertex,s.fragment), post(fullscreen,s.post) {
        main.require("camera",GL_FLOAT_MAT4);
        main.require("poseTable",GL_SAMPLER_BUFFER);
        main.require("sunVP",GL_FLOAT_MAT4);
        main.require("sun",GL_FLOAT_VEC3);
        main.require("eye",GL_FLOAT_VEC3);
        main.require("clockTime",GL_FLOAT);
        main.require("shadowMap",GL_SAMPLER_2D_SHADOW);
        main.require("paint",GL_SAMPLER_2D);
        main.require("visibility",GL_SAMPLER_2D);
        main.require("lightCount",GL_INT);
        main.require("coneCount",GL_INT);
        main.require("viewMode",GL_INT);
        main.require("lightPos[0]",GL_FLOAT_VEC4,static_cast<int>(light_limit));
        main.require("lightColor[0]",GL_FLOAT_VEC4,static_cast<int>(light_limit));
        main.require("coneAxis[0]",GL_FLOAT_VEC4,static_cast<int>(cone_limit));
        main.require("coneParams[0]",GL_FLOAT_VEC4,static_cast<int>(cone_limit));
        post.require("scene",GL_SAMPLER_2D);
        post.require("viewMode",GL_INT);
        const auto& image = s.paint;
        if (image.width <= 0 || image.height <= 0 ||
            image.rgb.size() != static_cast<std::size_t>(image.width)*image.height*3) {
            throw std::invalid_argument("invalid surface texture");
        }
        bind(0,paint);
        glPixelStorei(GL_UNPACK_ALIGNMENT,1);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGB8,image.width,image.height,0,GL_RGB,GL_UNSIGNED_BYTE,image.rgb.data());
        sampling(GL_LINEAR,GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
        glGenerateMipmap(GL_TEXTURE_2D);
        validate("material upload");
    }
};
Pipeline::Pipeline(const Sources& s) : data_(std::make_unique<Data>(s)) {}
Pipeline::~Pipeline() = default;

struct Renderer::Impl {
    Program depth{depth_vs,depth_fs}, hud{ui_vs,ui_fs};
    Texture shadow, atlas, visibility;
    Fbo depth_target;
    Array ui_array;
    Buffer ui_buffer;
    std::array<Mesh,static_cast<std::size_t>(Shape::count)> meshes;
    Mesh dynamic;
    SkinStream skin;
    Timers timers;
    std::unique_ptr<Targets> targets;

    Impl(int size, std::span<const std::uint8_t> pixels) {
        if (size < 1 || pixels.size() != static_cast<std::size_t>(size)*size) {
            throw std::invalid_argument("invalid text atlas");
        }
        for (std::size_t i = 0; i < meshes.size(); ++i) meshes[i].initialize(static_cast<Shape>(i));
        bind(0,shadow);
        glTexImage2D(GL_TEXTURE_2D,0,GL_DEPTH_COMPONENT24,shadow_size,shadow_size,0,GL_DEPTH_COMPONENT,GL_FLOAT,nullptr);
        sampling(GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_COMPARE_MODE,GL_COMPARE_REF_TO_TEXTURE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_COMPARE_FUNC,GL_LEQUAL);
        glBindFramebuffer(GL_FRAMEBUFFER,depth_target);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_TEXTURE_2D,shadow,0);
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);
        complete("shadow");
        glBindFramebuffer(GL_FRAMEBUFFER,0);
        bind(0,visibility);
        glTexImage2D(GL_TEXTURE_2D,0,GL_R32F,Cone::samples,static_cast<int>(cone_limit),0,GL_RED,GL_FLOAT,nullptr);
        sampling(GL_LINEAR);
        bind(0,atlas);
        glPixelStorei(GL_UNPACK_ALIGNMENT,1);
        glTexImage2D(GL_TEXTURE_2D,0,GL_R8,size,size,0,GL_RED,GL_UNSIGNED_BYTE,pixels.data());
        sampling(GL_LINEAR);
        glBindVertexArray(ui_array);
        glBindBuffer(GL_ARRAY_BUFFER,ui_buffer);
        for (GLuint i = 0; i < 3; ++i) glEnableVertexAttribArray(i);
        glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,sizeof(UiVertex),nullptr);
        glVertexAttribPointer(1,2,GL_FLOAT,GL_FALSE,sizeof(UiVertex),reinterpret_cast<void*>(offsetof(UiVertex,uv)));
        glVertexAttribPointer(2,4,GL_FLOAT,GL_FALSE,sizeof(UiVertex),reinterpret_cast<void*>(offsetof(UiVertex,color)));
        glBindVertexArray(0);
        validate("renderer setup");
    }

    void uniforms(Program& program, const Frame& frame, GLuint paint) {
        program.bind();
        glUniformMatrix4fv(program.location("camera"),1,GL_FALSE,glm::value_ptr(frame.camera));
        glUniformMatrix4fv(program.location("sunVP"),1,GL_FALSE,glm::value_ptr(frame.sun_camera));
        glUniform3fv(program.location("sun"),1,glm::value_ptr(frame.sun));
        glUniform3fv(program.location("eye"),1,glm::value_ptr(frame.eye));
        glUniform1f(program.location("clockTime"),frame.seconds);
        glUniform1i(program.location("shadowMap"),0);
        glUniform1i(program.location("paint"),1);
        glUniform1i(program.location("visibility"),2);
        glUniform1i(program.location("poseTable"),3);
        bind(0,shadow);
        bind(1,paint);
        bind(2,visibility);
        std::array<vec4,light_limit> positions{}, colors{};
        std::array<vec4,cone_limit> axes{}, limits{};
        const auto lights = std::min(light_limit,frame.lights.size());
        const auto cones = std::min(cone_limit,frame.cones.size());
        for (std::size_t i = 0; i < lights; ++i) {
            positions[i] = frame.lights[i].position_radius;
            colors[i] = frame.lights[i].color;
        }
        for (std::size_t i = 0; i < cones; ++i) {
            axes[i] = frame.cones[i].origin_axis;
            limits[i] = frame.cones[i].limits;
            glTexSubImage2D(GL_TEXTURE_2D,0,0,static_cast<int>(i),Cone::samples,1,GL_RED,GL_FLOAT,frame.cones[i].ranges.data());
        }
        glUniform1i(program.location("lightCount"),static_cast<int>(lights));
        glUniform1i(program.location("coneCount"),static_cast<int>(cones));
        glUniform4fv(program.location("lightPos[0]"),static_cast<int>(lights),glm::value_ptr(positions[0]));
        glUniform4fv(program.location("lightColor[0]"),static_cast<int>(lights),glm::value_ptr(colors[0]));
        glUniform4fv(program.location("coneAxis[0]"),static_cast<int>(cones),glm::value_ptr(axes[0]));
        glUniform4fv(program.location("coneParams[0]"),static_cast<int>(cones),glm::value_ptr(limits[0]));
    }
};

Renderer::Renderer(int size, std::span<const std::uint8_t> atlas) : impl_(std::make_unique<Impl>(size,atlas)) {}
Renderer::~Renderer() = default;
void Renderer::profile(bool enabled) {impl_->timers.enabled=enabled;}
std::vector<GpuTimes> Renderer::timings(bool drain) {return impl_->timers.collect(drain);}
std::uint64_t Renderer::submitted() const {return impl_->timers.serial;}

DrawStats Renderer::draw(const Frame& frame, const Pipeline& pipeline, const Overlay& ui, int w, int h,
                         View view, unsigned framebuffer) {
    if (w <= 0 || h <= 0) throw std::invalid_argument("empty viewport");
    auto& r = *impl_;
    auto& material = *pipeline.data_;
    if (!r.targets || r.targets->width != w || r.targets->height != h) {
        r.targets = std::make_unique<Targets>(w,h);
    }
    const auto& targets = *r.targets;
    DrawStats stats{0,0,0,w,h,targets.samples};
    for (std::size_t i = 0; i < r.meshes.size(); ++i) {
        stats.instances += static_cast<unsigned>(frame.groups[i].size());
        r.meshes[i].upload(frame.groups[i]);
    }

    r.dynamic.stream(frame);
    stats.dynamic_bytes=frame.vertices.size()*sizeof(StreamVertex)+frame.indices.size()*sizeof(std::uint32_t);
    r.skin.upload(frame.skin,stats);
    auto* stamp=r.timers.begin();
    if (!frame.indices.empty()) ++stats.instances;
    // Shadow pass and material pass reuse one instance upload per shape.
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glEnable(GL_MULTISAMPLE);
    glBindFramebuffer(GL_FRAMEBUFFER,r.depth_target);
    glViewport(0,0,shadow_size,shadow_size);
    glClear(GL_DEPTH_BUFFER_BIT);
    r.depth.bind();
    glUniform1i(r.depth.location("poseTable"),3);
    glUniformMatrix4fv(r.depth.location("sunVP"),1,GL_FALSE,glm::value_ptr(frame.sun_camera));
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.25f,2.0f);
    for (auto& mesh : r.meshes) mesh.draw(stats);
    r.dynamic.draw(stats);
    r.skin.draw(stats);
    glDisable(GL_POLYGON_OFFSET_FILL);
    r.timers.boundary(stamp,1);

    glBindFramebuffer(GL_FRAMEBUFFER,targets.scene);
    glViewport(0,0,w,h);
    glClearColor(0.006f,0.014f,0.032f,1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    r.uniforms(material.main,frame,material.paint);
    glUniform1i(material.main.location("viewMode"),static_cast<int>(view));
    for (auto& mesh : r.meshes) mesh.draw(stats);
    r.dynamic.draw(stats);
    r.skin.draw(stats);
    glDisable(GL_CULL_FACE);
    glDisable(GL_DEPTH_TEST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER,targets.scene);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER,targets.resolve);
    glBlitFramebuffer(0,0,w,h,0,0,w,h,GL_COLOR_BUFFER_BIT,GL_NEAREST);
    r.timers.boundary(stamp,2);

    glBindFramebuffer(GL_FRAMEBUFFER,framebuffer);
    bind(0,targets.hdr);
    material.post.bind();
    glUniform1i(material.post.location("scene"),0);
    glUniform1i(material.post.location("viewMode"),static_cast<int>(view));
    glBindVertexArray(r.ui_array);
    glDrawArrays(GL_TRIANGLES,0,3);
    r.timers.boundary(stamp,3);
    ++stats.calls;
    if (!ui.vertices.empty()) {
        r.hud.bind();
        glUniform2fv(r.hud.location("screen"),1,glm::value_ptr(ui.size));
        glUniform1i(r.hud.location("atlas"),0);
        bind(0,r.atlas);
        glBindBuffer(GL_ARRAY_BUFFER,r.ui_buffer);
        glBufferData(GL_ARRAY_BUFFER,static_cast<GLsizeiptr>(ui.vertices.size()*sizeof(UiVertex)),
                     ui.vertices.data(),GL_STREAM_DRAW);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
        glDrawArrays(GL_TRIANGLES,0,static_cast<GLsizei>(ui.vertices.size()));
        glDisable(GL_BLEND);
        ++stats.calls;
    }
    glBindVertexArray(0);
    glUseProgram(0);
    validate("frame");
    return stats;
}

std::vector<std::uint8_t> Renderer::read_rgba() const {
    if (!impl_->targets) throw std::logic_error("render before reading pixels");
    const auto& t = *impl_->targets;
    const auto stride = static_cast<std::size_t>(t.width)*4;
    std::vector<std::uint8_t> bytes(stride*t.height);
    glBindFramebuffer(GL_READ_FRAMEBUFFER,0);
    glReadBuffer(GL_BACK);
    glReadPixels(0,0,t.width,t.height,GL_RGBA,GL_UNSIGNED_BYTE,bytes.data());
    for (int y = 0; y < t.height / 2; ++y) {
        auto* row = bytes.data() + stride*y;
        std::swap_ranges(row,row+stride,bytes.data()+stride*(t.height-y-1));
    }
    validate("pixel readback");
    return bytes;
}

float Renderer::nearest_shadow_depth() const {
    std::vector<float> depth(shadow_size*shadow_size);
    glBindFramebuffer(GL_READ_FRAMEBUFFER,impl_->depth_target);
    glReadPixels(0,0,shadow_size,shadow_size,GL_DEPTH_COMPONENT,GL_FLOAT,depth.data());
    glBindFramebuffer(GL_READ_FRAMEBUFFER,0);
    validate("shadow readback");
    return *std::min_element(depth.begin(),depth.end());
}
} // namespace sentinel::gfx
