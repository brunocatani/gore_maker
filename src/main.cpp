#include "Actor.h"
#include "Crash.h"
#include "Hits.h"
#include "Images.h"
#include "Renderer.h"
#include "Scenario.h"
#include "Skin.h"
#include "Window.h"
#include <nlohmann/json.hpp>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

// gore_maker open <scenario.json> [--do <actions.json> --out <folder>]
// gore_maker render <scenario.json> --out <folder> [--software] [--reference <folder>]
//
// A scenario names a cooked actor, what is done to him and the cameras to look
// from (Scenario.h). `open` shows him in a window where shots, stabs, cuts and
// blows are aimed with the mouse and time is run forward. `render` is for
// tests: every camera writes one PNG per requested view, and report.json says
// where each entry landed and what each shape holds. An entry that meets no
// skin fails the run (exit 2). With a reference folder every image is compared
// with the approved one of the same name; a changed or missing one fails the
// run (exit 3) and leaves a *_changed.png marking the pixels.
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
        gore::hits::craterCuts(scenario.value("craterMeshCuts",false));
        if(scenario.contains("flesh")) {
            const auto& flesh=scenario.at("flesh");
            renderer.flesh(scenarioPath.parent_path()/flesh.at("meat").get<std::string>(),scenarioPath.parent_path()/flesh.at("collar").get<std::string>());
        }

        const auto played=gore::scenario::play(scenario.value("paint",json::array()),actor,skin,renderer);
        const std::size_t missed=played.missed;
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
        json report{{"scenario",scenarioPath.filename().string()},{"software",software},{"paint",played.laid},{"holds",holds},
            // What SCISSORS asked of the parts the lab does not draw yet.
            {"notDrawn",{{"decals",asked.decals},{"poolWounds",asked.poolWounds},{"poolVolume",asked.poolVolume},
                {"worldStains",asked.worldStains},{"goreInsides",asked.goreInsides}}},{"images",images},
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
        if(args.size()==2&&args[0]=="open")return gore::openWindow(args[1]);
        if(args.size()==6&&args[0]=="open"&&args[2]=="--do"&&args[4]=="--out")return gore::openWindow(args[1],args[3],args[5]);
        if(args.size()>=4&&args[0]=="render"&&args[2]=="--out") {
            bool software{};std::filesystem::path reference;
            for(std::size_t i=4;i<args.size();++i) {
                if(args[i]=="--software")software=true;
                else if(args[i]=="--reference"&&i+1<args.size())reference=args[++i];
                else throw std::runtime_error("unknown argument "+args[i]);
            }
            return render(args[1],args[3],software,reference);
        }
        std::fputs("usage: gore_maker open <scenario.json> [--do <actions.json> --out <folder>]\n      gore_maker render <scenario.json> --out <folder> [--software] [--reference <folder>]\n",stderr);
        return 64;
    }catch(const std::exception& error) {
        std::fprintf(stderr,"gore_maker: %s\n",error.what());
        return 1;
    }
}
