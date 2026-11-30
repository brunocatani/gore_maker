#include "Actor.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cstring>
#include <fstream>
#include <stdexcept>

namespace gore {
    namespace {
        // The descriptor's fields SCISSORS reads (SurfacePaintDraw.h): stream
        // size, UV, normal and skin offsets in 4-byte units, then the flags.
        constexpr std::uint64_t kHasPosition=1ull<<44,kHasNormal=1ull<<47,kSkinned=1ull<<50,kFullPrecision=1ull<<54;
        float halfToFloat(std::uint16_t h) {
            const std::uint32_t sign=(h&0x8000u)<<16,exponent=(h>>10)&0x1Fu,mantissa=h&0x3FFu;
            std::uint32_t bits{};
            if(exponent==0) {
                if(!mantissa)bits=sign;
                else {const float value=static_cast<float>(mantissa)*5.9604645e-8f;return sign?-value:value;}
            }
            else if(exponent==31)bits=sign|0x7F800000u|(mantissa<<13);
            else bits=sign|((exponent+112)<<23)|(mantissa<<13);
            float out{};std::memcpy(&out,&bits,4);return out;
        }
        std::vector<std::byte> readFile(const std::filesystem::path& path) {
            std::ifstream stream(path,std::ios::binary|std::ios::ate);
            if(!stream)throw std::runtime_error("cannot open "+path.string());
            std::vector<std::byte> data(static_cast<std::size_t>(stream.tellg()));
            stream.seekg(0);stream.read(reinterpret_cast<char*>(data.data()),static_cast<std::streamsize>(data.size()));
            return data;
        }
    }
    Rows compose(const Rows& a,const Rows& b) {
        Rows out{};
        for(int r=0;r<3;++r) {
            for(int c=0;c<4;++c)out[r*4+c]=a[r*4]*b[c]+a[r*4+1]*b[4+c]+a[r*4+2]*b[8+c];
            out[r*4+3]+=a[r*4+3];
        }
        return out;
    }
    std::array<float,3> apply(const Rows& m,const std::array<float,3>& p) {
        return {m[0]*p[0]+m[1]*p[1]+m[2]*p[2]+m[3],m[4]*p[0]+m[5]*p[1]+m[6]*p[2]+m[7],m[8]*p[0]+m[9]*p[1]+m[10]*p[2]+m[11]};
    }
    Shape::Vertex Shape::vertex(std::uint32_t index) const {
        Vertex v{};
        const std::byte* record=vertices.data()+static_cast<std::size_t>(index)*stride;
        if(desc&kFullPrecision)std::memcpy(v.bind.data(),record,12);
        else {std::uint16_t h[3];std::memcpy(h,record,6);v.bind={halfToFloat(h[0]),halfToFloat(h[1]),halfToFloat(h[2])};}
        const auto unorm=[&](std::size_t offset,std::array<float,3>& out) {
            const auto* b=reinterpret_cast<const std::uint8_t*>(record+offset);
            out={b[0]/127.5f-1.0f,b[1]/127.5f-1.0f,b[2]/127.5f-1.0f};
        };
        if(desc&kHasNormal)unorm(static_cast<std::size_t>((desc>>16)&0xF)*4,v.normal);
        unorm(static_cast<std::size_t>((desc>>20)&0xF)*4,v.tangent);
        const std::byte* skin=record+static_cast<std::size_t>((desc>>28)&0xF)*4;
        std::uint16_t halves[4];std::memcpy(halves,skin,8);
        // The fourth weight is what the first three leave, as the engine's skinning shader takes it.
        const float w0=halfToFloat(halves[0]),w1=halfToFloat(halves[1]),w2=halfToFloat(halves[2]);
        v.weight={w0,w1,w2,1.0f-std::min(1.0f,std::max(0.0f,w0+w1+w2))};
        std::memcpy(v.bone.data(),skin+8,4);
        return v;
    }
    std::vector<Rows> Shape::palette() const {
        std::vector<Rows> out;out.reserve(bones.size());
        for(const auto& bone:bones)out.push_back(compose(bone.world,bone.skinToBone));
        return out;
    }
    std::array<float,3> Shape::posed(const Vertex& v,const std::vector<Rows>& palette) const {
        std::array<float,3> out{};
        for(int k=0;k<4;++k) {
            if(v.bone[k]>=palette.size())continue;
            const auto p=apply(palette[v.bone[k]],v.bind);
            for(int a=0;a<3;++a)out[a]+=v.weight[k]*p[a];
        }
        return out;
    }
    Actor loadActor(const std::filesystem::path& path) {
        std::ifstream stream(path);
        if(!stream)throw std::runtime_error("cannot open "+path.string());
        const auto document=nlohmann::json::parse(stream);
        if(document.value("kind","")!="gore-maker-actor"||document.value("version",0)!=1)throw std::runtime_error(path.string()+" is not a version 1 actor file");
        auto binary=path;binary.replace_extension(".bin");
        const auto blob=readFile(binary);
        const auto slice=[&](const nlohmann::json& view) {
            const std::size_t start=view.at(0).get<std::size_t>(),bytes=view.at(1).get<std::size_t>();
            if(start+bytes>blob.size())throw std::runtime_error(binary.string()+" is shorter than its actor file says");
            return std::vector<std::byte>(blob.begin()+static_cast<std::ptrdiff_t>(start),blob.begin()+static_cast<std::ptrdiff_t>(start+bytes));
        };
        Actor actor;
        for(const auto& entry:document.at("shapes")) {
            Shape shape;
            shape.name=entry.value("name","");shape.material=entry.value("material","");
            const auto surface=entry.value("surface","skin");
            shape.surface=surface=="hard"?Surface::Hard:surface=="absorbent"?Surface::Absorbent:Surface::Skin;
            shape.desc=std::stoull(entry.at("desc").get<std::string>(),nullptr,16);
            shape.stride=entry.at("stride").get<std::uint32_t>();shape.vertexCount=entry.at("vertexCount").get<std::uint32_t>();
            shape.vertices=slice(entry.at("vertices"));
            const auto indices=slice(entry.at("indices"));
            shape.indices.resize(indices.size()/2);std::memcpy(shape.indices.data(),indices.data(),shape.indices.size()*2);
            for(const auto& b:entry.at("bones")) {
                Bone bone;bone.name=b.value("name","");
                bone.world=b.at("world").get<Rows>();bone.skinToBone=b.at("skinToBone").get<Rows>();
                shape.bones.push_back(std::move(bone));
            }
            if(entry.contains("baseColour"))shape.baseColour=slice(entry.at("baseColour"));
            if(!(shape.desc&kHasPosition)||!(shape.desc&kSkinned)||shape.stride!=static_cast<std::uint32_t>(shape.desc&0xF)*4||
                shape.vertices.size()!=static_cast<std::size_t>(shape.vertexCount)*shape.stride||shape.bones.empty()||shape.bones.size()>256)
                throw std::runtime_error("shape "+shape.name+" does not have the skinned vertex layout the paint shaders read");
            actor.shapes.push_back(std::move(shape));
        }
        if(actor.shapes.empty())throw std::runtime_error(path.string()+" holds no shape");
        for(const auto& b:document.value("skeleton",nlohmann::json::array())) {
            Bone bone;bone.name=b.value("name","");bone.world=b.at("world").get<Rows>();
            actor.skeleton.push_back(std::move(bone));
        }
        return actor;
    }
}
