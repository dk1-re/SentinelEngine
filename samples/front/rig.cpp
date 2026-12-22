#include "presentation.hpp"
#include <glm/gtc/matrix_transform.hpp>

namespace front {
namespace {
using namespace gfx;
void block(BoundMesh& mesh,const model::Model& source,int bone,int material,
           vec3 center,vec3 span,vec3 axis={0,1,0}) {
    auto& mat=source.materials.at(material);
    auto face=[&](vec3 u,vec3 v) {
        const auto n=glm::cross(u,v);
        auto i=std::uint32_t(mesh.points.size());
        const auto y=glm::normalize(axis);
        const auto x=glm::normalize(glm::cross(y,vec3(0,0,1)));
        const glm::mat3 basis(x,y,glm::cross(x,y));
        for (vec3 a:{n-u-v,n+u-v,n+u+v,n-u+v}) {
            mesh.points.push_back({center+basis*(a*span*.5f),basis*n,float(material),
                {mat.roughness,mat.metallic},{float(bone),0,0,0},{1,0,0,0}});
        }
        mesh.indices.insert(mesh.indices.end(),{i,i+1,i+2,i,i+2,i+3});
    };
    const vec3 a{1,0,0},b{0,1,0},c{0,0,1};
    face(a,b);face(-a,b);face(b,c);face(-b,c);face(c,a);face(-c,a);
}
}
// The two simplified meshes are specific to Kestrel. They keep the original
// bind space, joint indices, material slots, muzzle and team lights.
std::shared_ptr<const gfx::Rig> build_rig(const model::Model& src) {
    using namespace gfx;
    if (src.bones.size()!=15 || src.materials.size()!=8 ||
        src.materials[0].name!="Hull" || src.materials[4].name!="Optics")
        throw std::invalid_argument("incompatible Kestrel LOD layout");
    auto rig=std::make_shared<Rig>();
    rig->joints=unsigned(src.bones.size());
    rig->materials=unsigned(src.materials.size());
    auto& full=rig->levels[0];
    full.indices=src.indices;
    full.points.reserve(src.points.size());
    for (const auto& v:src.points) {
        auto& m=src.materials[v.material];
        auto& p=full.points.emplace_back();
        p.position=v.position;p.normal=v.normal;p.material=float(v.material);
        p.brdf={m.roughness,m.metallic};
        for (int i=0;i<4;++i){p.joints[i]=float(v.joints[i]);p.weights[i]=v.weights[i];}
    }
    for (int level=1;level<3;++level) {
        auto& m=rig->levels[level];
        const bool mid=level==1;
        block(m,src,0,1,{0,.58f,0},{1.04f,.39f,.84f});
        block(m,src,1,0,{-.06f,1,0},{1.04f,.45f,.87f});
        block(m,src,1,4,{0,1.24f,0},{.62f,.06f,.31f});
        if (mid) {
            block(m,src,1,4,{.47f,1.06f,0},{.06f,.08f,.53f});
            block(m,src,0,3,{0,.77f,0},{.93f,.13f,.86f});
            for (float side:{-.36f,.36f}) {
                block(m,src,2,2,{.72f,1,side},{.75f,.165f,.18f});
                block(m,src,2,4,{1.1f,1,side},{.05f,.14f,.13f});
                block(m,src,1,3,{-.4f,1.03f,side},{.25f,.39f,.27f});
            }
        } else block(m,src,2,2,{.74f,1,0},{.80f,.17f,.24f});
        for (int j=3;j<15;j+=3) {
            auto pivot=[&](int id){return -vec3(src.bones[id].inverse[3]);};
            const vec3 a=pivot(j),b=pivot(j+1),c=pivot(j+2);
            if (mid) {
                block(m,src,j,2,(a+b)*.5f,{.22f,glm::length(b-a),.24f},b-a);
                block(m,src,j+1,3,b,{.34f,.32f,.35f});
                block(m,src,j+2,1,c-vec3(0,.05f,0),{.46f,.18f,.41f});
            }
            block(m,src,j+1,mid?0:3,(b+c)*.5f,{.32f,glm::length(c-b)+.21f,.3f},c-b);
        }
    }
    return rig;
}
} // namespace front
