#include "Hits.h"
#include "Engine.h"
#include "EngineTypes.h"
#include "Renderer.h"
#include <ActorHits.h>
#include <Blood.h>
#include <BloodHit.h>
#include <BloodPools.h>
#include <BodyCuts.h>
#include <DeathVoices.h>
#include <GoreInsides.h>
#include <VanillaBlood.h>
#include <WeaponBlood.h>
#include <WorldPaint.h>
#include <cstring>
#include <stdexcept>

namespace gore::hits {
    namespace {
        // The lab's actor, as SCISSORS names an actor: by form ID.
        constexpr std::uint32_t kActorForm=1;
        // The one round the hit being struck fires, under an ammunition form of the lab's own.
        constexpr std::uint32_t kRoundForm=0x00F00001;
        bool roundKnown{};float roundDiameter{},roundEnergy{};
        Asked counts{};
        bool started{};
        // The lab's moment, in seconds ago; blood's clock and the paint clock both read it.
        constexpr double kNowSeconds=100000.0;
        constexpr float kFrame=1.0f/90.0f; // the headset's frame
        float ago{};
        std::uint32_t swings{};
        // The world round him, as ROCK answers blood's question about it: no
        // surface anywhere yet, so every drop flies until it is gone.
        rock::api::Status ROCK_CALL emptyWorld(rock::api::OwnerToken,const rock::api::collision::SurfaceTrianglesRequest*,rock::api::collision::SurfaceTriangle*,
            std::uint32_t,rock::api::collision::SurfaceTrianglesResult* result) noexcept {
            if(result)*result={};
            return rock::api::Status::Ok;
        }
    }
    namespace {
        void frame() {
            static rock::api::collision::Api world{};
            world.queryWorldSurfaceTriangles=emptyWorld;
            scissors::Services services{};
            services.collision=&world;
            const rock::api::core::Snapshot snapshot{};
            scissors::blood::update(services,snapshot);
        }
    }
    float moment() {return ago;}
    void at(float seconds) {ago=seconds;gore::laidAgo(seconds);}
    void clear() {scissors::blood::clearSession();engine::forget();counts={};}
    void start() {
        if(started)return;
        if(!scissors::blood::install())throw std::runtime_error("SCISSORS' blood did not install");
        scissors::blood::enable(true);
        started=true;
    }
    Outcome strike(const Described& d) {
        namespace blood=scissors::blood;
        if(!started)throw std::runtime_error("hits::start was not called");
        blood::Hit hit{};
        hit.point={d.point[0],d.point[1],d.point[2]};hit.velocity={d.velocity[0],d.velocity[1],d.velocity[2]};
        // As the hit thread reads a native hit (BloodEngine.cpp): the impact's normal, else back along the travel.
        const blood::Vec normal{d.normal[0],d.normal[1],d.normal[2]};
        if(!blood::unit(normal,hit.outward)&&!blood::unit(blood::mul(hit.velocity,-1.0f),hit.outward))hit.outward={0.0f,0.0f,1.0f};
        hit.cause=blood::Cause::None;
        for(std::size_t i=0;i<std::size(blood::kCauses);++i)if(d.cause==blood::kCauses[i])hit.cause=static_cast<blood::Cause>(i);
        if(hit.cause==blood::Cause::None)throw std::runtime_error("unknown cause '"+d.cause+"'");
        hit.target=kActorForm;hit.humanHead=true;
        hit.damage=d.damage;hit.range=d.range;hit.handgun=d.handgun;
        hit.spot=d.spot=="head"?blood::Spot::Head:d.spot=="limb"?blood::Spot::Limb:blood::Spot::Torso;
        roundKnown=d.roundKnown;roundDiameter=d.diameter;roundEnergy=d.energy;
        hit.ammo=d.roundKnown?kRoundForm:0u;
        const auto named=[](const std::string& name,std::initializer_list<const char*> names,const char* what) {
            std::uint8_t index{};
            for(const char* candidate:names){if(name==candidate)return index;++index;}
            throw std::runtime_error("unknown "+std::string(what)+" '"+name+"'");
        };
        hit.stroke=static_cast<scissors::blade::Stroke>(named(d.stroke,{"unknown","pierce","slash","flat"},"stroke"));
        hit.phase=static_cast<scissors::native_melee::Phase>(named(d.phase,{"contact","deep","skewer","entry","draw"},"phase"));
        hit.depth=d.depth;hit.edge={d.edge[0],d.edge[1],d.edge[2]};hit.bladeWidth=d.bladeWidth;hit.bladeThickness=d.bladeThickness;
        // As a strike is read (BloodEngine.cpp): an insertion's normal points back out along the blade,
        // and a contact's faces the blow.
        const bool inserted=hit.phase==scissors::native_melee::Phase::Deep||hit.phase==scissors::native_melee::Phase::Skewer||hit.phase==scissors::native_melee::Phase::Entry;
        if(inserted)(void)blood::unit(blood::mul(hit.velocity,-1.0f),hit.outward);
        else if(hit.phase==scissors::native_melee::Phase::Contact&&blood::dot(hit.outward,hit.velocity)>0.0f)hit.outward=blood::mul(hit.outward,-1.0f);
        if(d.swung)hit.swing=++swings;

        Outcome out{};
        {
            // One hit crosses his skin for the wound's place and again for what it lays, as on the hit thread.
            const scissors::decals::SkinSession posedOnce;
            static blood::Random random{0x6C8E9CF5u};
            out.wound=blood::struck(engine::actor(),hit,nullptr,random);
        }
        out.family=blood::art::kFamilyNames[static_cast<std::size_t>(hit.plan.family)];
        out.spray=blood::kSprays[static_cast<std::size_t>(hit.plan.spray)];
        out.onSkin=hit.skin;out.exits=hit.exits;out.grazes=hit.grazes;out.stays=hit.stays;
        out.point={hit.point.x,hit.point.y,hit.point.z};out.exit={hit.exit.x,hit.exit.y,hit.exit.z};
        // The swing's path arrives once the swing is over (PhysicalMelee), before the frame that lays its cut.
        if(d.swung) {
            blood::SwingPath path{};
            path.swing=hit.swing;path.target=kActorForm;path.contacts=2;
            path.start={d.point[0],d.point[1],d.point[2]};path.end={d.swingEnd[0],d.swingEnd[1],d.swingEnd[2]};
            path.normal={d.normal[0],d.normal[1],d.normal[2]};path.milliseconds=static_cast<std::uint64_t>(d.swingSeconds*1000.0f);
            blood::swingPath(path);
        }
        // The game thread's turn: the queued hit opens, soaks and marks.
        frame();
        return out;
    }
    void advance(float from,float to) {
        if(!started)throw std::runtime_error("hits::start was not called");
        for(float then=from-kFrame;then>to;then-=kFrame){at(then);frame();}
        at(to);frame();
    }
    Asked asked() {
        Asked out=counts;
        out.decals=static_cast<std::uint32_t>(engine::placed().size());
        return out;
    }
}

// What blood asks the engine (BloodHit.h), answered for the lab's actor.
namespace scissors::blood::host {
    RE::NiAVObject* skinOf(RE::Actor&) {return gore::engine::root();}
    RE::TESObjectCELL* cellOf(RE::Actor&) {return gore::engine::cell();}
    RE::Actor* actorOf(std::uint32_t form) {return woundable(form);}
    RE::Actor* woundable(std::uint32_t form) {return form==gore::hits::kActorForm?&gore::engine::actor():nullptr;}
    std::uint32_t formOf(RE::Actor&) {return gore::hits::kActorForm;}
    bool dead(RE::Actor&) {return false;}
    double seconds() {return gore::hits::kNowSeconds-static_cast<double>(gore::hits::ago);}
    bool player(RE::Actor&) {return false;}
    bool bloodless(RE::Actor&) {return false;}
    bool round(std::uint32_t ammoForm,float& diameter,float& energy) {
        if(ammoForm!=gore::hits::kRoundForm||!gore::hits::roundKnown)return false;
        diameter=gore::hits::roundDiameter;energy=gore::hits::roundEnergy;return true;
    }
    // The wound art's texture sets are the game's forms: none here, and the decals that would take them are only recorded.
    bool artReady() {return true;}
    RE::BGSTextureSet* art(std::size_t,std::uint32_t) {return nullptr;}
    // Native hits are the game's; the lab describes its own (hits::strike).
    bool read(RE::Actor&,RE::HitData&,float,Random&,Hit&,native_melee::Submitted&) {return false;}
}

// The modules blood calls that the lab does not run yet: counted, not drawn.
namespace scissors {
    namespace actor_hits {bool installed() noexcept {return true;}}
    namespace death_voices {Voice verdict(std::uint32_t) noexcept {return Voice::Undecided;}}
    namespace vanilla_blood {std::size_t sample(std::span<Particle>) noexcept {return 0;}}
    namespace blood_pools {
        bool install() noexcept {return true;}
        void wounded(RE::Actor&,const RE::NiPoint3&,float volume) noexcept {++gore::hits::counts.poolWounds;gore::hits::counts.poolVolume+=volume;}
        void severed(RE::Actor&,const RE::NiPoint3&) noexcept {}
        void update(Services&,const rock::api::core::Snapshot&,std::uint32_t&,bool) noexcept {}
        void clearSession() noexcept {}
        void drawDrops(std::span<const AirborneDrop>) noexcept {}
    }
    namespace body_cuts {
        void cut(RE::Actor&,const RE::NiPoint3&,const RE::NiPoint3&,float) noexcept {++gore::hits::counts.bodyCuts;}
        void update() noexcept {}
        void clearSession() noexcept {}
    }
    namespace gore_insides {void open(RE::Actor&,const RE::NiPoint3&,const RE::NiPoint3&,float) noexcept {++gore::hits::counts.goreInsides;}}
    namespace weapon_blood {
        void wounded(const Wound&) noexcept {++gore::hits::counts.weaponWounds;}
        void update(Services&) noexcept {}
        void clearSession() noexcept {}
    }
    namespace world_paint {
        void stain(const RE::NiPoint3&,const RE::NiPoint3&,const RE::NiPoint3&,float,float,std::uint16_t) noexcept {++gore::hits::counts.worldStains;}
        void publish() noexcept {}
        void clearSession() noexcept {}
    }
}
