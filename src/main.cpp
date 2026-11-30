#include "Actor.h"
#include "Crash.h"
#include "Hits.h"
#include "Images.h"
#include "Renderer.h"
#include "Skin.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

// gore_maker render <scenario.json> --out <folder> [--software] [--reference <folder>]
//
// A scenario names a cooked actor, the paint to lay on him and the cameras to
// look from. Paint is aimed the way a shot or a blade arrives: a line from a
// point along a direction (the actor's own frame, game units, Z up, his front
// toward +Y). Where it first meets his skin, SCISSORS' own laying code lays it,
// on every shape it reaches there. Every camera writes one PNG per requested
// view, and report.json says where each piece of paint landed and what each
// shape holds. A piece of paint that meets no skin fails the run (exit 2).
// With a reference folder every image is compared with the approved one of the
// same name; a changed or missing one fails the run (exit 3) and leaves a
// *_changed.png marking the pixels.
namespace {
    using json=nlohmann::json;
    using gore::Vec3;

    // An image matches its reference when no more than kChangedShare of its
    // pixels have a channel more than kChannelTolerance (of 255) apart: room
    // for a rasteriser update's rounding, none for a visible change.
    constexpr std::uint32_t kChannelTolerance=6;
    constexpr double kChangedShare=0.0005;

    Vec3 vec(const json& value) {return {value.at(0).get<float>(),value.at(1).get<float>(),value.at(2).get<float>()};}
    json list(const Vec3& v) {return json::array({v[0],v[1],v[2]});}

    std::uint32_t nameIn(const std::string& name,std::initializer_list<const char*> names,const char* what) {
        std::uint32_t index{};
        for(const char* candidate:names){if(name==candidate)return index;++index;}
        std::string all;
        for(const char* candidate:names){all+=all.empty()?"":", ";all+=candidate;}
        throw std::runtime_error("unknown "+std::string(what)+" '"+name+"' (one of: "+all+")");
    }

    int render(const std::filesystem::path& scenarioPath,const std::filesystem::path& out,bool software,const std::filesystem::path& reference) {
        std::ifstream stream(scenarioPath);
        if(!stream)throw std::runtime_error("cannot open "+scenarioPath.string());
        const json scenario=json::parse(stream,nullptr,true,true);
        const auto actor=gore::loadActor(scenarioPath.parent_path()/scenario.at("actor").get<std::string>());
        const gore::Skin skin(actor);

        const auto size=scenario.value("size",std::vector<std::uint32_t>{1024,1024});
        gore::Renderer renderer(size.at(0),size.at(1),software);
        renderer.load(actor);
        gore::hits::start();
        if(scenario.contains("flesh")) {
            const auto& flesh=scenario.at("flesh");
            renderer.flesh(scenarioPath.parent_path()/flesh.at("meat").get<std::string>(),scenarioPath.parent_path()/flesh.at("collar").get<std::string>());
        }

        std::size_t missed{};
        // Everything happens at its own moment (age: seconds ago), oldest first, and
        // SCISSORS' update runs through the time between: blood runs and dries meanwhile.
        const json entries=scenario.value("paint",json::array());
        std::vector<std::size_t> order(entries.size());
        for(std::size_t i=0;i<order.size();++i)order[i]=i;
        const auto ageOf=[&](std::size_t i){return entries[i].value("age",0.0f);};
        std::stable_sort(order.begin(),order.end(),[&](std::size_t a,std::size_t b){return ageOf(a)>ageOf(b);});
        float ago=order.empty()?0.0f:ageOf(order.front());
        json laid=json::array();
        for(std::size_t i=0;i<entries.size();++i)laid.push_back(nullptr);
        for(const std::size_t index:order) {
            const auto& entry=entries[index];
            if(ageOf(index)<ago){gore::hits::advance(ago,ageOf(index));ago=ageOf(index);}
            const std::string type=entry.at("type").get<std::string>();
            const Vec3 from=vec(entry.at("from")),toward=vec(entry.at("toward"));
            json record{{"type",type}};
            const auto hit_=skin.cast(from,toward);
            const auto& hit=hit_;
            if(!hit) {
                record["landed"]=false;laid[index]=record;++missed;
                continue;
            }
            record["landed"]=true;record["shape"]=actor.shapes[hit->shape].name;record["world"]=list(hit->world);
            if(type=="hit") {
                // A whole hit, as the game hands one to SCISSORS: its blood code finds the
                // skin, plans the wound and lays everything a hit of that kind lays.
                gore::hits::Described hit;
                hit.cause=entry.value("cause","ballistic");
                hit.point=hit_->world;hit.normal=hit_->normal;
                // speed: metres a second; SCISSORS reads travel in game units a second.
                // travel: the way the round or the weapon moves, when that is not the line it is aimed along (a slash).
                const Vec3 travel=entry.contains("travel")?vec(entry.at("travel")):toward;
                const float speed=entry.value("speed",300.0f)*69.99f/std::sqrt(travel[0]*travel[0]+travel[1]*travel[1]+travel[2]*travel[2]);
                hit.velocity={travel[0]*speed,travel[1]*speed,travel[2]*speed};
                hit.stroke=entry.value("stroke","unknown");hit.phase=entry.value("phase","contact");hit.depth=entry.value("depth",0.0f);
                if(entry.contains("across"))hit.edge=vec(entry.at("across"));
                hit.bladeWidth=entry.value("bladeWidth",0.0f);hit.bladeThickness=entry.value("bladeThickness",0.0f);
                if(entry.contains("stretch")) {
                    // A swing: its path runs to where the same line, moved by `stretch`, meets the skin.
                    const Vec3 stretch=vec(entry.at("stretch"));
                    const auto end=skin.cast({from[0]+stretch[0],from[1]+stretch[1],from[2]+stretch[2]},toward);
                    if(!end){record["landed"]=false;++missed;laid[index]=record;continue;}
                    hit.swung=true;hit.swingEnd=end->world;hit.swingSeconds=entry.value("swingSeconds",0.15f);
                    record["worldEnd"]=list(end->world);
                }
                hit.damage=entry.value("damage",30.0f);hit.range=entry.value("range",0.0f);
                hit.spot=entry.value("spot","torso");hit.handgun=entry.value("handgun",false);
                if(entry.contains("round")) {
                    hit.roundKnown=true;hit.diameter=entry.at("round").at("diameter").get<float>();hit.energy=entry.at("round").at("energy").get<float>();
                }
                hit.age=entry.value("age",0.0f);
                const auto outcome=gore::hits::strike(hit);
                record["cause"]=hit.cause;record["wound"]=outcome.wound;record["family"]=outcome.family;record["spray"]=outcome.spray;
                record["onSkin"]=outcome.onSkin;record["exits"]=outcome.exits;record["grazes"]=outcome.grazes;record["stays"]=outcome.stays;
                if(outcome.exits)record["exit"]=list(outcome.exit);
                laid[index]=record;
                continue;
            }
            const float radius=entry.at("radius").get<float>(),strength=entry.value("strength",1.0f),age=entry.value("age",0.0f);
            if(type=="trail") {
                // A run's trail: one mark on the hit shape, to where the same line, moved by `stretch`, meets that shape.
                const Vec3 stretch=vec(entry.at("stretch"));
                const auto end=skin.cast({from[0]+stretch[0],from[1]+stretch[1],from[2]+stretch[2]},toward);
                if(!end||end->shape!=hit->shape){record["landed"]=false;++missed;laid[index]=record;continue;}
                renderer.trail(hit->shape,hit->bind,end->bind,radius,strength,age);
                record["worldEnd"]=list(end->world);
            }else {
                gore::Lay lay;
                lay.kind=static_cast<gore::Lay::Kind>(nameIn(type,{"blood","bruise","flush","speckle","burn","hole"},"paint type"));
                lay.point=hit->world;lay.radius=radius;lay.strength=strength;lay.age=age;
                if(lay.kind==gore::Lay::Kind::Hole) {
                    const float length=std::sqrt(toward[0]*toward[0]+toward[1]*toward[1]+toward[2]*toward[2]);
                    lay.into={toward[0]/length,toward[1]/length,toward[2]/length};
                    lay.across=entry.contains("across")?vec(entry.at("across")):Vec3{0.0f,0.0f,1.0f};
                    lay.profile=nameIn(entry.value("profile","bulletEntry"),{"bulletEntry","bulletExit","crater","slit","split","laserBurn","plasmaBurn"},"hole profile");
                    lay.radiusSide=entry.value("radiusSide",radius);lay.depth=entry.value("depth",2.0f);lay.ragged=entry.value("ragged",0.25f);
                }
                renderer.lay(lay);
            }
            laid[index]=record;
        }
        if(ago>0.0f)gore::hits::advance(ago,0.0f);
        const auto asked=gore::hits::asked();
        json holds=json::array();
        std::size_t marks{},holes{};
        for(const auto& p:renderer.painted()) {
            holds.push_back({{"shape",actor.shapes[p.shape].name},{"marks",p.marks},{"holes",p.holes}});
            marks+=p.marks;holes+=p.holes;
        }

        std::filesystem::create_directories(out);
        const auto views=scenario.value("views",std::vector<std::string>{"lit"});
        json images=json::array();
        std::size_t changed{};
        for(const auto& entry:scenario.at("cameras")) {
            gore::Camera camera;
            camera.name=entry.at("name").get<std::string>();
            // Without a target the camera looks at the middle of the body.
            camera.target=entry.contains("target")?vec(entry.at("target")):
                Vec3{(skin.low[0]+skin.high[0])*0.5f,(skin.low[1]+skin.high[1])*0.5f,(skin.low[2]+skin.high[2])*0.5f};
            camera.yaw=entry.value("yaw",0.0f);camera.pitch=entry.value("pitch",0.0f);
            camera.distance=entry.value("distance",150.0f);camera.fov=entry.value("fov",35.0f);
            renderer.render(camera);
            for(const auto& view:views) {
                const auto which=static_cast<gore::View>(nameIn(view,{"lit","albedo","normal","gloss","specular"},"view"));
                const auto file=out/(camera.name+"_"+view+".png");
                renderer.save(which,file);
                json image{{"file",file.filename().string()}};
                if(!reference.empty()) {
                    const auto difference=gore::compare(file,reference/file.filename(),kChannelTolerance,out/(camera.name+"_"+view+"_changed.png"));
                    const bool same=difference.comparable&&difference.share()<=kChangedShare;
                    image["reference"]=difference.comparable?(same?"same":"changed"):"missing";
                    image["changedShare"]=difference.share();image["worstChannel"]=difference.worst;
                    if(!same) {
                        ++changed;
                        std::printf("  %s: %s (%.3f%% of pixels, worst channel %u)\n",file.filename().string().c_str(),
                            difference.comparable?"changed":"no reference of that size",100.0*difference.share(),difference.worst);
                    }
                }
                images.push_back(image);
            }
        }
        json report{{"scenario",scenarioPath.filename().string()},{"software",software},{"paint",laid},{"holds",holds},
            // What SCISSORS asked of the parts the lab does not draw yet.
            {"notDrawn",{{"decals",asked.decals},{"poolWounds",asked.poolWounds},{"poolVolume",asked.poolVolume},
                {"worldStains",asked.worldStains},{"bodyCuts",asked.bodyCuts},{"goreInsides",asked.goreInsides}}},{"images",images},
            {"body",{{"low",list(skin.low)},{"high",list(skin.high)}}}};
        std::ofstream(out/"report.json")<<report.dump(1)<<'\n';
        std::printf("%zu images, %zu marks, %zu holes, %zu missed, %zu changed -> %s\n",images.size(),marks,holes,missed,changed,out.string().c_str());
        return missed?2:changed?3:0;
    }
}

int main(int argc,char** argv) {
    gore::reportCrashes();
    try {
        std::vector<std::string> args(argv+1,argv+argc);
        if(args.size()>=4&&args[0]=="render"&&args[2]=="--out") {
            bool software{};std::filesystem::path reference;
            for(std::size_t i=4;i<args.size();++i) {
                if(args[i]=="--software")software=true;
                else if(args[i]=="--reference"&&i+1<args.size())reference=args[++i];
                else throw std::runtime_error("unknown argument "+args[i]);
            }
            return render(args[1],args[3],software,reference);
        }
        std::fputs("usage: gore_maker render <scenario.json> --out <folder> [--software] [--reference <folder>]\n",stderr);
        return 64;
    }catch(const std::exception& error) {
        std::fprintf(stderr,"gore_maker: %s\n",error.what());
        return 1;
    }
}
