#include "sentinel/assets/model.hpp"
#include <nlohmann/json.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace sentinel::model {
namespace {
using Json=nlohmann::json;
void require(bool ok) {
    if (!ok) throw std::invalid_argument("unsupported or malformed glTF skin");
}
std::size_t natural(const Json& x) {
    require(x.is_number_unsigned() && x.get<std::uint64_t>()<0x40000000);
    return x.get<std::size_t>();
}
std::size_t offset(const Json& x) {
    return x.contains("byteOffset")?natural(x.at("byteOffset")):0;
}
float number(const Json& x,float cap=10000) {
    require(x.is_number());
    const auto n=x.get<float>();
    require(std::isfinite(n) && std::abs(n)<=cap);
    return n;
}
glm::vec3 triple(const Json& a) {
    require(a.is_array() && (a.size()==3 || a.size()==4));
    return {number(a.at(0)),number(a.at(1)),number(a.at(2))};
}
std::uint32_t word(std::string_view bytes,std::size_t at) {
    static_assert(std::endian::native==std::endian::little);
    require(at<=bytes.size() && bytes.size()-at>=4);
    std::uint32_t n{};
    std::memcpy(&n,bytes.data()+at,4);
    return n;
}
struct Array {
    const char* base{};
    std::size_t count{},stride{};
    template<class T> T get(std::size_t index,std::size_t component=0) const {
        T value{};
        std::memcpy(&value,base+stride*index+component*sizeof(T),sizeof(T));
        if constexpr (std::is_same_v<T,float>) require(std::isfinite(value) && std::abs(value)<10000);
        return value;
    }
    glm::vec3 vec(std::size_t i) const { return {get<float>(i),get<float>(i,1),get<float>(i,2)}; }
};
struct Reader {
    const Json& doc;
    std::string_view bin;
    Array array(const Json& id,int component,std::string_view kind,std::size_t width) const {
        const auto& a=doc.at("accessors").at(natural(id));
        require(a.at("componentType")==component && a.at("type").get<std::string>()==kind && !a.contains("sparse") &&
                !a.value("normalized",false));
        const auto& v=doc.at("bufferViews").at(natural(a.at("bufferView")));
        require(natural(v.at("buffer"))==0);
        const auto first=offset(v),bytes=natural(v.at("byteLength")),start=offset(a),count=natural(a.at("count"));
        const auto unit=component==5123?2u:4u;
        const auto element=width*unit;
        const auto stride=v.contains("byteStride")?natural(v.at("byteStride")):element;
        require(count && count<=1000000 && stride>=element && stride<=252 && stride%unit==0 &&
                first<=bin.size() && bytes<=bin.size()-first && start<=bytes && (first+start)%unit==0 &&
                element<=bytes-start && count-1<=(bytes-start-element)/stride);
        return {bin.data()+first+start,count,stride};
    }
};
void skeleton(const Reader& r,Model& m) {
    const auto& nodes=r.doc.at("nodes");
    const auto& skins=r.doc.at("skins");
    require(skins.size()==1);
    const auto& s=skins.at(0);
    const auto& ids=s.at("joints");
    auto inv=r.array(s.at("inverseBindMatrices"),5126,"MAT4",16);
    const auto n=ids.size();
    require(n>0 && n<=max_joints && inv.count==n && nodes.size()==n+1 &&
            nodes.at(n).at("mesh")==0 && nodes.at(n).at("skin")==0);
    for (const auto* key:{"matrix","scale","rotation","translation","children"}) require(!nodes.at(n).contains(key));
    m.bones.resize(n);
    for (std::size_t i=0;i<n;++i) {
        const auto& node=nodes.at(i);
        require(natural(ids.at(i))==i && !node.contains("rotation") && !node.contains("scale") &&
                !node.contains("matrix") && !node.contains("mesh"));
        auto& bone=m.bones[i];
        if (i) require(bone.parent>=0);
        bone.name=node.at("name").get<std::string>();
        bone.offset=triple(node.at("translation"));
        for (int k=0;k<16;++k) bone.inverse[k/4][k%4]=inv.get<float>(i,k);
        if (node.contains("children")) for (const auto& item:node.at("children")) {
            auto child=natural(item);
            require(child>i && child<n && m.bones[child].parent<0);
            m.bones[child].parent=int(i);
        }
    }
    Pose rest;
    rest.fill(glm::quat{1,0,0,0});
    auto identity=m.palette(rest);
    for (std::size_t i=0;i<n;++i) for(int c=0;c<4;++c)
        require(glm::length(identity[i][c]-glm::mat4(1)[c])<0.002f);
}
void geometry(const Reader& r,Model& m) {
    for (const auto& item:r.doc.at("materials")) {
        const auto& p=item.at("pbrMetallicRoughness");
        const auto color=triple(p.at("baseColorFactor"));
        const auto rough=number(p.at("roughnessFactor"),1),metal=number(p.at("metallicFactor"),1);
        require(rough>=0 && metal>=0 && glm::all(glm::greaterThanEqual(color,glm::vec3(0))) &&
                glm::all(glm::lessThanEqual(color,glm::vec3(1))) && m.materials.size()<64);
        const float emit=item.contains("emissiveFactor")?glm::length(triple(item.at("emissiveFactor"))):0.f;
        m.materials.push_back({item.at("name").get<std::string>(),color,std::max(.09f,rough),metal,emit*2.8f});
    }
    require(r.doc.at("meshes").size()==1);
    for (const auto& primitive:r.doc.at("meshes").at(0).at("primitives")) {
        const auto& a=primitive.at("attributes");
        require(primitive.value("mode",4)==4 && !primitive.contains("targets"));
        const auto mat=natural(primitive.at("material"));
        const auto pos=r.array(a.at("POSITION"),5126,"VEC3",3);
        const auto norm=r.array(a.at("NORMAL"),5126,"VEC3",3);
        const auto joints=r.array(a.at("JOINTS_0"),5123,"VEC4",4);
        const auto weights=r.array(a.at("WEIGHTS_0"),5126,"VEC4",4);
        const auto faces=r.array(primitive.at("indices"),5123,"SCALAR",1);
        const auto start=m.points.size();
        require(mat<m.materials.size() && pos.count==norm.count && pos.count==joints.count &&
                pos.count==weights.count && faces.count%3==0 && start+pos.count<=200000 &&
                faces.count+m.indices.size()<=600000);
        for (std::size_t i=0;i<pos.count;++i) {
            Point v;
            v.position=pos.vec(i);
            v.normal=norm.vec(i);
            v.material=mat;
            require(std::abs(glm::length(v.normal)-1)<.01f);
            float sum=0;
            for (int k=0;k<4;++k) {
                v.joints[k]=joints.get<std::uint16_t>(i,k);
                v.weights[k]=weights.get<float>(i,k);
                require(v.joints[k]<m.bones.size() && v.weights[k]>=0);
                sum+=v.weights[k];
            }
            require(std::abs(sum-1)<.001f);
            m.points.push_back(v);
        }
        for (std::size_t i=0;i<faces.count;++i) {
            auto index=faces.get<std::uint16_t>(i);
            require(index<pos.count);
            m.indices.push_back(static_cast<std::uint32_t>(start+index));
        }
    }
    require(!m.indices.empty());
}
void animations(const Reader& r,Model& m) {
    for (const auto& anim:r.doc.at("animations")) {
        Clip clip;
        clip.name=anim.at("name").get<std::string>();
        require(!clip.name.empty() && m.clips.size()<32 &&
                !std::ranges::any_of(m.clips,[&](auto& c){return c.name==clip.name;}));
        std::array<bool,max_joints> visited{};
        for (const auto& channel:anim.at("channels")) {
            const auto& sampler=anim.at("samplers").at(natural(channel.at("sampler")));
            const auto id=natural(channel.at("target").at("node"));
            require(id<m.bones.size() && !visited[id] && channel.at("target").at("path")=="rotation" &&
                    sampler.value("interpolation",std::string("LINEAR"))=="LINEAR");
            visited[id]=true;
            Track tr;
            tr.bone=id;
            const auto time=r.array(sampler.at("input"),5126,"SCALAR",1);
            const auto q=r.array(sampler.at("output"),5126,"VEC4",4);
            require(time.count==q.count && time.count<=4096);
            for (std::size_t i=0;i<q.count;++i) {
                const float t=time.get<float>(i);
                require(t>=0 && (!i || t>tr.seconds.back()));
                glm::quat rotation(q.get<float>(i,3),q.get<float>(i),q.get<float>(i,1),q.get<float>(i,2));
                require(std::abs(glm::length(rotation)-1)<.01f);
                tr.seconds.push_back(t);
                tr.values.push_back(glm::normalize(rotation));
                clip.length=std::max(clip.length,t);
            }
            clip.tracks.push_back(std::move(tr));
        }
        require(clip.length>0);
        m.clips.push_back(std::move(clip));
    }
    require(!m.clips.empty());
}
} // namespace

Model load_glb(std::string_view bytes) {
    require(bytes.size()<=16*1024*1024 && word(bytes,0)==0x46546c67 && word(bytes,4)==2 &&
            word(bytes,8)==bytes.size() && word(bytes,16)==0x4e4f534a);
    const auto size=word(bytes,12);
    require(size%4==0 && size<=1024*1024 && size+28<=bytes.size());
    const auto binary=word(bytes,20+size);
    require(word(bytes,24+size)==0x004e4942 && binary%4==0 && binary==bytes.size()-28-size);
    const auto doc=Json::parse(bytes.substr(20,size),[](int depth,Json::parse_event_t,Json&){
        require(depth<32);
        return true;
    });
    const auto& buffer=doc.at("buffers").at(0);
    const auto byte_count=natural(buffer.at("byteLength"));
    require(doc.at("asset").at("version")=="2.0" && !doc.contains("extensionsRequired") &&
            doc.at("buffers").size()==1 && !buffer.contains("uri") &&
            byte_count<=binary && binary-byte_count<4);
    Reader r{doc,bytes.substr(28+size,byte_count)};
    Model m;
    skeleton(r,m);
    geometry(r,m);
    animations(r,m);
    return m;
}
glm::quat Track::sample(float t) const {
    require(std::isfinite(t) && !seconds.empty() && values.size()==seconds.size());
    if (t<=seconds.front()) return values.front();
    if (t>=seconds.back()) return values.back();
    const auto upper=std::size_t(std::upper_bound(seconds.begin(),seconds.end(),t)-seconds.begin());
    const auto low=upper-1;
    return glm::slerp(values[low],values[upper],(t-seconds[low])/(seconds[upper]-seconds[low]));
}
std::size_t Model::clip(std::string_view name) const {
    for (std::size_t i=0;i<clips.size();++i) if (clips[i].name==name) return i;
    throw std::invalid_argument("missing animation "+std::string(name));
}
Pose Model::sample(std::size_t id,float seconds,bool loop) const {
    const auto& sequence=clips.at(id);
    require(std::isfinite(seconds) && seconds>=0);
    if (loop) seconds=std::fmod(seconds,sequence.length);
    Pose result;
    result.fill(glm::quat{1,0,0,0});
    for (const auto& track:sequence.tracks) result[track.bone]=track.sample(seconds);
    return result;
}
Pose blend(const Pose& from,const Pose& to,float alpha,std::size_t joints) {
    require(joints<=max_joints && alpha>=0 && alpha<=1);
    auto result=from;
    for (std::size_t i=0;i<joints;++i) result[i]=glm::slerp(from[i],to[i],alpha);
    return result;
}
Palette Model::palette(const Pose& local) const {
    Palette skin;
    skin.fill(glm::mat4(1));
    for (std::size_t i=0;i<bones.size();++i) {
        const auto& b=bones[i];
        auto parent=b.parent<0?glm::mat4(1):skin[b.parent];
        skin[i]=glm::translate(parent,b.offset)*glm::mat4_cast(local[i]);
    }
    for (std::size_t i=0;i<bones.size();++i) skin[i]*=bones[i].inverse;
    return skin;
}
Skin Model::skin(const Point& p,const Palette& matrices) {
    glm::vec4 out(0),normal(0);
    for (int k=0;k<4;++k) if (p.weights[k]>0) {
        const auto& matrix=matrices[p.joints[k]];
        out+=(matrix*glm::vec4(p.position,1))*p.weights[k];
        normal+=(matrix*glm::vec4(p.normal,0))*p.weights[k];
    }
    // Opposed joint rotations can cancel a blended normal entirely.
    const auto n=glm::vec3(normal);
    return {glm::vec3(out),glm::dot(n,n)>1e-12f?glm::normalize(n):p.normal};
}
} // namespace sentinel::model
