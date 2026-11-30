#include "Engine.h"
#include "EngineTypes.h"
#include <BodyCuts.h>
#include <BodyCutsCrater.h>
#include <DecalsCrossing.h>
#include <SkinSearch.h>
#include <WoundBones.h>
#include <RE/NetImmerse/NiAVObject.h>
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
        // stored normals, the triangles it draws now (its own, or what the
        // craters left of them) and SCISSORS' search order and boxes.
        struct Posed {
            const Shape* shape{};
            std::vector<RE::NiPoint3> world,bind,normals;
            std::vector<std::uint16_t> indices;std::uint64_t cutVersion{};
            std::vector<std::uint32_t> order;
            std::vector<scissors::skin_search::Box> boxes;
            [[nodiscard]] scissors::skin_search::Mesh<RE::NiPoint3> search() const {
                return {world,indices,static_cast<std::uint32_t>(indices.size()/3),order};
            }
        };
        struct Loaded {
            const Actor* actor{};
            Block actorBlock,rootBlock,cellBlock;
            // The wound bones his skin names (wound_bones::kBones), each a block
            // whose world transform is the bone's; null where no shape is skinned to it.
            std::array<std::unique_ptr<Block>,scissors::wound_bones::kBones.size()> bones;
            std::vector<std::unique_ptr<Block>> blocks;
            std::vector<Posed> posed;
        };
        std::unique_ptr<Loaded> loaded;
        std::vector<Placed> placements;
        std::uint64_t cutsMade{};
        Loaded& now() {
            if(!loaded)throw std::runtime_error("no actor is loaded");
            return *loaded;
        }
        Posed* posedOf(const RE::NiAVObject* object) {
            const int index=shapeOf(object);
            return index<0?nullptr:&now().posed[static_cast<std::size_t>(index)];
        }
    }
    void load(const Actor& actor) {
        loaded=std::make_unique<Loaded>();
        loaded->actor=&actor;
        for(const auto& shape:actor.shapes) {
            loaded->blocks.push_back(std::make_unique<Block>());
            // Attached, as SCISSORS reads a shape that is still in his scene.
            reinterpret_cast<RE::NiAVObject*>(loaded->blocks.back()->bytes.data())->parent=reinterpret_cast<RE::NiNode*>(loaded->rootBlock.bytes.data());
            Posed posed;posed.shape=&shape;posed.indices=shape.indices;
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
        for(std::size_t i=0;i<scissors::wound_bones::kBones.size();++i) {
            // The skeleton's bone, else the one a shape is skinned to by that name.
            const Bone* found=nullptr;
            for(const auto& bone:actor.skeleton)if(!found&&_stricmp(bone.name.c_str(),scissors::wound_bones::kBones[i])==0)found=&bone;
            for(const auto& shape:actor.shapes)for(const auto& bone:shape.bones)
                if(!found&&_stricmp(bone.name.c_str(),scissors::wound_bones::kBones[i])==0)found=&bone;
            if(!found)continue;
            loaded->bones[i]=std::make_unique<Block>();
            // The engine applies a bone's rotation by its columns (wound_bones): the transpose of the cooked rows.
            auto& world=reinterpret_cast<RE::NiAVObject*>(loaded->bones[i]->bytes.data())->world;
            for(int r=0;r<3;++r)for(int c=0;c<3;++c)world.rotate.entry[r][static_cast<std::size_t>(c)]=found->world[static_cast<std::size_t>(c)*4+static_cast<std::size_t>(r)];
            world.translate={found->world[3],found->world[7],found->world[11]};world.scale=1.0f;
        }
    }
    RE::TESObjectCELL* cell() {return reinterpret_cast<RE::TESObjectCELL*>(now().cellBlock.bytes.data());}
    const std::vector<Placed>& placed() {return placements;}
    void forget() {placements.clear();}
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
    const std::vector<std::uint16_t>& drawn(std::size_t shape) {return now().posed.at(shape).indices;}
    std::uint64_t cutVersion(std::size_t shape) {return now().posed.at(shape).cutVersion;}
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
    bool faceGenShape(const RE::NiAVObject*) noexcept {return false;}
    bool isDecalNode(const RE::NiAVObject*) noexcept {return false;}
    void followHeads() noexcept {}
    SkinTimes takeSkinTimes() noexcept {return {};}
    // The game's decal manager is not here: a wound decal is recorded, and counts as placed.
    bool place(const Placement& placement) noexcept {
        gore::engine::placements.push_back({{placement.position.x,placement.position.y,placement.position.z},placement.length,placement.skin!=nullptr});
        return true;
    }
    bool crossSkin(RE::NiAVObject* skin,const RE::NiPoint3& start,const RE::NiPoint3& direction,float length,float reach,Crossing& crossing) noexcept {
        crossing={};
        RE::NiPoint3 along{};
        if(skin!=gore::engine::root()||!crossing_detail::unit(direction,along)||!(length>0.0f))return false;
        for(std::size_t i=0;i<gore::engine::shapes();++i) {
            const auto* mesh=gore::engine::posedOf(gore::engine::object(i));
            ++crossing.posed;
            const auto search=mesh->search();
            crossPosed(search,mesh->boxes,static_cast<std::uint32_t>(mesh->world.size()),start,along,length,reach,crossing);
        }
        if(crossing.found)crossing.nearby=false;
        return crossing.found||crossing.nearby;
    }
    bool posedShape(RE::NiAVObject* shape,PosedShape& out) noexcept {
        const auto* posed=gore::engine::posedOf(shape);
        if(!posed)return false;
        out.world=posed->world;out.bind=posed->bind;out.normals=posed->normals;out.indices=posed->indices;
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
            const auto& weights=found.weights;const auto& indices=mesh->indices;
            const auto &a=mesh->bind[indices[found.triangle*3]],&b=mesh->bind[indices[found.triangle*3+1]],&c=mesh->bind[indices[found.triangle*3+2]];
            out[count++]={object,
                {a.x*weights.x+b.x*weights.y+c.x*weights.z,a.y*weights.x+b.y*weights.y+c.y*weights.z,a.z*weights.x+b.z*weights.y+c.z*weights.z},std::sqrt(found.distance2),
                found.triangle,weights};
        }
        return count;
    }
}

// SCISSORS' body cuts on the cooked actor: BodyCuts.cpp's crater with the same
// kernel (BodyCutsCrater.h), on the lab's own index lists where the game's are
// the engine's index buffers. Every shape counts as one a crater can cut.
namespace scissors::body_cuts {
    void cut(RE::Actor& actor,const RE::NiPoint3& centre,const RE::NiPoint3& into,float radius) noexcept {
        if(&actor!=&gore::engine::actor()||!(radius>0.0f))return;
        const float length=std::sqrt(into.x*into.x+into.y*into.y+into.z*into.z);
        if(!(length>1e-4f))return;
        const RE::NiPoint3 axis{into.x/length,into.y/length,into.z/length};
        std::array<decals::BindPoint,8> found{};
        const std::size_t count=decals::bindPoints(gore::engine::root(),centre,radius,decals::Surfaces::Skin,found.data(),found.size());
        for(std::size_t f=0;f<count;++f) {
            auto* mesh=gore::engine::posedOf(found[f].shape);
            if(!mesh||!collapse(mesh->indices,mesh->world,centre,axis,radius,static_cast<std::uint32_t>(gore::engine::cutsMade)))continue;
            ++mesh->cutVersion;++gore::engine::cutsMade;
        }
    }
    bool indexFor(const RE::NiAVObject*,void*&,std::uint32_t&) noexcept {return false;}
    bool isCut(const RE::NiAVObject* shape) noexcept {
        const auto* mesh=gore::engine::posedOf(shape);
        return mesh&&mesh->cutVersion;
    }
    void update() noexcept {}
    void clearSession() noexcept {
        if(!gore::engine::loaded)return;
        for(auto& mesh:gore::engine::loaded->posed){mesh.indices=mesh.shape->indices;mesh.cutVersion=0;}
        gore::engine::cutsMade=0;
    }
}

// The wound bones of the cooked actor (WoundBonesEngine.cpp's part in game).
namespace scissors::wound_bones {
    bool of(RE::Actor& actor,Bones& bones) noexcept {
        bones.fill(nullptr);
        if(&actor!=&gore::engine::actor())return false;
        for(std::size_t i=0;i<bones.size();++i)
            if(gore::engine::loaded->bones[i])bones[i]=reinterpret_cast<RE::NiAVObject*>(gore::engine::loaded->bones[i]->bytes.data());
        return bones[kTorso]!=nullptr;
    }
}
