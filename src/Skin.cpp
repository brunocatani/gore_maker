#include "Skin.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace gore {
    namespace {
        Vec3 sub(const Vec3& a,const Vec3& b){return {a[0]-b[0],a[1]-b[1],a[2]-b[2]};}
        Vec3 cross(const Vec3& a,const Vec3& b){return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};}
        float dot(const Vec3& a,const Vec3& b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
        Vec3 unit(const Vec3& v){const float l=std::sqrt(dot(v,v));return l>1e-6f?Vec3{v[0]/l,v[1]/l,v[2]/l}:Vec3{0.0f,0.0f,1.0f};}
    }
    Vec3 SkinHit::bindDirection(const Vec3& w) const {
        return unit({toBind[0]*w[0]+toBind[1]*w[1]+toBind[2]*w[2],toBind[3]*w[0]+toBind[4]*w[1]+toBind[5]*w[2],toBind[6]*w[0]+toBind[7]*w[1]+toBind[8]*w[2]});
    }
    Skin::Skin(const Actor& actor) {
        low={std::numeric_limits<float>::max(),std::numeric_limits<float>::max(),std::numeric_limits<float>::max()};
        high={std::numeric_limits<float>::lowest(),std::numeric_limits<float>::lowest(),std::numeric_limits<float>::lowest()};
        for(const auto& shape:actor.shapes) {
            Posed posed;posed.shape=&shape;posed.palette=shape.palette();
            posed.vertices.reserve(shape.vertexCount);posed.world.reserve(shape.vertexCount);
            for(std::uint32_t i=0;i<shape.vertexCount;++i) {
                posed.vertices.push_back(shape.vertex(i));
                const auto p=shape.posed(posed.vertices.back(),posed.palette);
                for(int a=0;a<3;++a){low[a]=std::min(low[a],p[a]);high[a]=std::max(high[a],p[a]);}
                posed.world.push_back(p);
            }
            _shapes.push_back(std::move(posed));
        }
    }
    std::optional<SkinHit> Skin::cast(const Vec3& from,const Vec3& direction) const {
        const Vec3 d=unit(direction);
        std::optional<SkinHit> best;
        for(std::size_t s=0;s<_shapes.size();++s) {
            const auto& posed=_shapes[s];const auto& indices=posed.shape->indices;
            for(std::size_t t=0;t+2<indices.size();t+=3) {
                const std::uint16_t corner[3]{indices[t],indices[t+1],indices[t+2]};
                if(corner[0]>=posed.world.size()||corner[1]>=posed.world.size()||corner[2]>=posed.world.size())continue;
                const Vec3& a=posed.world[corner[0]];
                const Vec3 e1=sub(posed.world[corner[1]],a),e2=sub(posed.world[corner[2]],a);
                const Vec3 p=cross(d,e2);
                const float det=dot(e1,p);
                if(std::fabs(det)<1e-9f)continue;
                const Vec3 s0=sub(from,a);
                const float u=dot(s0,p)/det;
                if(u<0.0f||u>1.0f)continue;
                const Vec3 q=cross(s0,e1);
                const float v=dot(d,q)/det;
                if(v<0.0f||u+v>1.0f)continue;
                const float distance=dot(e2,q)/det;
                if(distance<=0.0f||(best&&distance>=best->distance))continue;
                SkinHit hit;hit.shape=static_cast<std::uint32_t>(s);hit.distance=distance;
                const float share[3]{1.0f-u-v,u,v};
                // The blended bone rotation at the point: the corners' own, by their shares.
                float m[9]{};
                for(int c=0;c<3;++c) {
                    const auto& vertex=posed.vertices[corner[c]];
                    for(int a=0;a<3;++a){hit.world[a]+=share[c]*posed.world[corner[c]][a];hit.bind[a]+=share[c]*vertex.bind[a];}
                    for(int k=0;k<4;++k) {
                        if(vertex.bone[k]>=posed.palette.size())continue;
                        const auto& rows=posed.palette[vertex.bone[k]];
                        for(int r=0;r<3;++r)for(int col=0;col<3;++col)m[r*3+col]+=share[c]*vertex.weight[k]*rows[r*4+col];
                    }
                }
                // Its inverse by cofactors, as the paint vertex shader takes it.
                const Vec3 r0{m[0],m[1],m[2]},r1{m[3],m[4],m[5]},r2{m[6],m[7],m[8]};
                const Vec3 c0=cross(r1,r2),c1=cross(r2,r0),c2=cross(r0,r1);
                const float volume=dot(r0,c0);
                if(std::fabs(volume)<1e-9f)continue;
                hit.toBind={c0[0]/volume,c1[0]/volume,c2[0]/volume,c0[1]/volume,c1[1]/volume,c2[1]/volume,c0[2]/volume,c1[2]/volume,c2[2]/volume};
                Vec3 normal=unit(cross(e1,e2));
                if(dot(normal,d)>0.0f)normal={-normal[0],-normal[1],-normal[2]};
                hit.normal=normal;
                best=hit;
            }
        }
        return best;
    }
}
