#pragma once
#include "mesh.hpp"
#include "program.hpp"
#include <cmath>

namespace sentinel::gfx::detail {
class SkinStream {
    std::shared_ptr<const Rig> owner_;
    std::array<Mesh,3> meshes_;
    Texture table_;
    Buffer storage_;
    GLint max_rows_{};
    std::size_t size_{};

    static void verify(const Rig& rig) {
        if (rig.joints<1 || rig.joints>64 || rig.materials<1 || rig.materials>64)
            throw std::invalid_argument("invalid rig layout");
        for (const auto& mesh:rig.levels) {
            if (mesh.indices.size()%3 || mesh.indices.empty() || mesh.indices.size()>2000000 ||
                mesh.points.size()>1000000) throw std::invalid_argument("invalid mesh size");
            for (auto k:mesh.indices) if (k>=mesh.points.size()) throw std::invalid_argument("invalid mesh index");
            auto id=[](float n,unsigned limit){return n>=0 && n<float(limit) && n==std::floor(n);};
            for (const auto& v:mesh.points) {
                if (!id(v.material,rig.materials)) throw std::invalid_argument("bad material id");
                float total=0;
                for (int j=0;j<4;++j) {
                    if (!id(v.joints[j],rig.joints) || !(v.weights[j]>=0))
                        throw std::invalid_argument("bad joint id or weight");
                    total+=v.weights[j];
                }
                if (std::abs(total-1)>.001f) throw std::invalid_argument("invalid weights");
            }
        }
    }
public:
    SkinStream() {
        glGetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE,&max_rows_);
        glBindBuffer(GL_TEXTURE_BUFFER,storage_);
        const vec4 dummy(0);
        glBufferData(GL_TEXTURE_BUFFER,sizeof(dummy),&dummy,GL_STREAM_DRAW);
        glActiveTexture(GL_TEXTURE3);
        glBindTexture(GL_TEXTURE_BUFFER,table_);
        glTexBuffer(GL_TEXTURE_BUFFER,GL_RGBA32F,storage_);
    }
    void upload(const SkinBatch& skin,DrawStats& stats) {
        glActiveTexture(GL_TEXTURE3);
        glBindTexture(GL_TEXTURE_BUFFER,table_);
        if (!skin.geometry) {
            for (auto& mesh:meshes_) mesh.upload({});
            return;
        }
        auto& rig=*skin.geometry;
        if (skin.palette.size()>std::size_t(max_rows_) || skin.palette.size()>16777216)
            throw std::length_error("pose table exceeds GPU limit");
        if (skin.geometry!=owner_) {
            verify(rig);
            size_=0;
            owner_.reset();
            for (std::size_t i=0;i<meshes_.size();++i) {
                const auto& data=rig.levels[i];
                meshes_[i].attach(data);
                size_+=data.points.size()*sizeof(BoundVertex)+data.indices.size()*sizeof(GLuint);
            }
            validate("rig upload");
            owner_=skin.geometry;
        }
        stats.static_bytes=size_;
        if (!skin.palette.empty()) {
            auto bytes=skin.palette.size()*sizeof(vec4);
            glBindBuffer(GL_TEXTURE_BUFFER,storage_);
            glBufferData(GL_TEXTURE_BUFFER,GLsizeiptr(bytes),skin.palette.data(),GL_STREAM_DRAW);
            stats.dynamic_bytes+=bytes;
        }
        for (std::size_t i=0;i<meshes_.size();++i) {
            const auto& batch=skin.groups[i];
            for (const auto& inst:batch) {
                const auto& s=inst.surface;
                if (!(s.z==-2 && s.x>=0 && std::floor(s.x)==s.x && s.x+4*float(rig.joints)<=float(skin.palette.size())
                   && s.y>=0 && std::floor(s.y)==s.y && s.y+float(rig.materials)<=float(skin.palette.size())))
                    throw std::invalid_argument("invalid palette range");
            }
            meshes_[i].upload(batch);
            stats.instances+=unsigned(batch.size());
            stats.skinned+=unsigned(batch.size());
            stats.dynamic_bytes+=batch.size()*sizeof(Instance);
        }
    }
    void draw(DrawStats& stats) const { for (auto& mesh:meshes_) mesh.draw(stats); }
};
} // namespace sentinel::gfx::detail
