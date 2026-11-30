#include "Engine.h"
#include "EngineTypes.h"
#include <SkinSearch.h>
#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <vector>

namespace gore::engine {
    namespace {
        // An identity SCISSORS can hold a counted reference to (NiPointer): the
        // count sits where NiRefObject keeps it and starts far from zero, so
        // releasing a reference never reaches the object's deleter.
        struct Block {
            alignas(16) std::array<std::byte,0x400> bytes{};
            Block() {const std::uint32_t held=0x40000000;std::memcpy(bytes.data()+8,&held,sizeof(held));}
        };
        // A shape as decals' searches read it: posed and stored positions,
        // stored normals, the drawn triangles and SCISSORS' search order and boxes.
        struct Posed {
            const Shape* shape{};
            std::vector<RE::NiPoint3> world,bind,normals;
            std::vector<std::uint32_t> order;
            std::vector<scissors::skin_search::Box> boxes;
            [[nodiscard]] scissors::skin_search::Mesh<RE::NiPoint3> search() const {
                return {world,shape->indices,static_cast<std::uint32_t>(shape->indices.size()/3),order};
            }
        };
        struct Loaded {
            const Actor* actor{};
            Block actorBlock,rootBlock;
            std::vector<std::unique_ptr<Block>> blocks;
            std::vector<Posed> posed;
        };
        std::unique_ptr<Loaded> loaded;
        Loaded& now() {
            if(!loaded)throw std::runtime_error("no actor is loaded");
            return *loaded;
        }
        const Posed* posedOf(const RE::NiAVObject* object) {
            const int index=shapeOf(object);
            return index<0?nullptr:&now().posed[static_cast<std::size_t>(index)];
        }
    }
    void load(const Actor& actor) {
        loaded=std::make_unique<Loaded>();
        loaded->actor=&actor;
        for(const auto& shape:actor.shapes) {
            loaded->blocks.push_back(std::make_unique<Block>());
            Posed posed;posed.shape=&shape;
            const auto palette=shape.palette();
            for(std::uint32_t i=0;i<shape.vertexCount;++i) {
                const auto vertex=shape.vertex(i);
                const auto world=shape.posed(vertex,palette);
                posed.world.push_back({world[0],world[1],world[2]});
                posed.bind.push_back({vertex.bind[0],vertex.bind[1],vertex.bind[2]});
                posed.normals.push_back({vertex.normal[0],vertex.normal[1],vertex.normal[2]});
            }
            scissors::skin_search::searchOrder<RE::NiPoint3>(posed.bind,shape.indices,posed.order);
            scissors::skin_search::boxRuns(posed.search(),posed.boxes);
            loaded->posed.push_back(std::move(posed));
        }
    }
    RE::Actor& actor() {return *reinterpret_cast<RE::Actor*>(now().actorBlock.bytes.data());}
    RE::NiAVObject* root() {return reinterpret_cast<RE::NiAVObject*>(now().rootBlock.bytes.data());}
    RE::NiAVObject* object(std::size_t shape) {return reinterpret_cast<RE::NiAVObject*>(now().blocks.at(shape)->bytes.data());}
    int shapeOf(const RE::NiAVObject* object) {
        if(!loaded)return -1;
        for(std::size_t i=0;i<loaded->blocks.size();++i)
            if(reinterpret_cast<const RE::NiAVObject*>(loaded->blocks[i]->bytes.data())==object)return static_cast<int>(i);
        return -1;
    }
    const Shape& shape(std::size_t index) {return now().actor->shapes.at(index);}
    std::size_t shapes() {return now().actor->shapes.size();}
}

// decals' posed-skin queries on the cooked actor. What they answer follows
// Decals.cpp: the same shapes by surface, the same nearest-triangle search and
// bind point. The actor has no hair shapes yet, so the hair queries find none.
namespace scissors::decals {
    SkinSession::SkinSession() noexcept {}
    SkinSession::~SkinSession() {}
    bool hairOverlay(const RE::NiAVObject*) noexcept {return false;}
    bool hairStrands(const RE::NiAVObject*) noexcept {return false;}
    bool hair(const RE::NiAVObject*) noexcept {return false;}
    bool bareSkin(const RE::NiAVObject* shape) noexcept {
        const int index=gore::engine::shapeOf(shape);
        return index>=0&&gore::engine::shape(static_cast<std::size_t>(index)).surface==gore::Surface::Skin;
    }
    std::size_t crossHair(RE::NiAVObject*,const RE::NiPoint3&,const RE::NiPoint3&,float,HairCrossing*,std::size_t) noexcept {return 0;}
    bool posedShape(RE::NiAVObject* shape,PosedShape& out) noexcept {
        const auto* posed=gore::engine::posedOf(shape);
        if(!posed)return false;
        out.world=posed->world;out.bind=posed->bind;out.normals=posed->normals;out.indices=posed->shape->indices;
        return true;
    }
    std::size_t bindPoints(RE::NiAVObject* skin,const RE::NiPoint3& point,float reach,Surfaces surfaces,BindPoint* out,std::size_t capacity) noexcept {
        if(skin!=gore::engine::root()||!out||!capacity||!(reach>0.0f))return 0;
        // Hair overlays alone: the actor has none.
        if(surfaces==Surfaces::HairOverlay)return 0;
        std::size_t count{};
        for(std::size_t i=0;i<gore::engine::shapes()&&count<capacity;++i) {
            auto* object=gore::engine::object(i);
            if(surfaces==Surfaces::BareSkin&&!bareSkin(object))continue;
            const auto* mesh=gore::engine::posedOf(object);
            skin_search::Nearest<RE::NiPoint3> found{};
            if(!skin_search::nearest(mesh->search(),mesh->boxes,point,reach,found))continue;
            const auto& weights=found.weights;const auto& indices=mesh->shape->indices;
            const auto &a=mesh->bind[indices[found.triangle*3]],&b=mesh->bind[indices[found.triangle*3+1]],&c=mesh->bind[indices[found.triangle*3+2]];
            out[count++]={object,
                {a.x*weights.x+b.x*weights.y+c.x*weights.z,a.y*weights.x+b.y*weights.y+c.y*weights.z,a.z*weights.x+b.z*weights.y+c.z*weights.z},std::sqrt(found.distance2),
                found.triangle,weights};
        }
        return count;
    }
}
