#include "Actor.h"
#include "Images.h"
#include "Renderer.h"
#include "Skin.h"
#include <nlohmann/json.hpp>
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
// toward +Y), laid where it first meets his skin. Every camera writes one PNG
// per requested view, and report.json says where each piece of paint landed.
// A piece of paint that meets no skin fails the run (exit 2). With a
// reference folder every image is compared with the approved one of the same
// name; a changed or missing one fails the run (exit 3) and leaves a
// *_changed.png marking the pixels.
namespace {
    using json=nlohmann::json;
    using gore::Vec3;

    Vec3 vec(const json& value) {return {value.at(0).get<float>(),value.at(1).get<float>(),value.at(2).get<float>()};}
    json list(const Vec3& v) {return json::array({v[0],v[1],v[2]});}

    std::uint32_t nameIn(const std::string& name,std::initializer_list<const char*> names,const char* what) {
        std::uint32_t index{};
        for(const char* candidate:names){if(name==candidate)return index;++index;}
        std::string all;
        for(const char* candidate:names){all+=all.empty()?"":", ";all+=candidate;}
        throw std::runtime_error("unknown "+std::string(what)+" '"+name+"' (one of: "+all+")");
    }

    // An image matches its reference when no more than kChangedShare of its
    // pixels have a channel more than kChannelTolerance (of 255) apart: room
    // for a rasteriser update's rounding, none for a visible change.
    constexpr std::uint32_t kChannelTolerance=6;
    constexpr double kChangedShare=0.0005;

    int render(const std::filesystem::path& scenarioPath,const std::filesystem::path& out,bool software,const std::filesystem::path& reference) {
        std::ifstream stream(scenarioPath);
        if(!stream)throw std::runtime_error("cannot open "+scenarioPath.string());
        const json scenario=json::parse(stream,nullptr,true,true);
        const auto actor=gore::loadActor(scenarioPath.parent_path()/scenario.at("actor").get<std::string>());
        const gore::Skin skin(actor);

        gore::Paint paint;
        json laid=json::array();
        std::size_t missed{};
        for(const auto& entry:scenario.value("paint",json::array())) {
            const std::string type=entry.at("type").get<std::string>();
            const Vec3 from=vec(entry.at("from")),toward=vec(entry.at("toward"));
            json record{{"type",type}};
            const auto hit=skin.cast(from,toward);
            if(!hit) {
                record["landed"]=false;laid.push_back(record);++missed;
                continue;
            }
            record["landed"]=true;record["shape"]=actor.shapes[hit->shape].name;record["world"]=list(hit->world);record["bind"]=list(hit->bind);
            if(type=="hole") {
                gore::Hole hole;
                hole.shape=hit->shape;hole.centre=hit->bind;hole.into=hit->bindDirection(toward);
                hole.across=hit->bindDirection(entry.contains("across")?vec(entry.at("across")):Vec3{0.0f,0.0f,1.0f});
                hole.profile=nameIn(entry.value("profile","bulletEntry"),{"bulletEntry","bulletExit","crater","slit","split","laserBurn","plasmaBurn"},"hole profile");
                hole.radiusAcross=entry.at("radius").get<float>();hole.radiusSide=entry.value("radiusSide",hole.radiusAcross);
                hole.depth=entry.value("depth",2.0f);hole.ragged=entry.value("ragged",0.25f);hole.age=entry.value("age",0.0f);
                paint.holes.push_back(hole);
            }else {
                gore::Mark mark;
                mark.shape=hit->shape;mark.from=mark.to=hit->bind;
                mark.kind=nameIn(type,{"blood","bruise","speckle","burn","coat","flush"},"paint type");
                mark.radius=entry.at("radius").get<float>();mark.strength=entry.value("strength",1.0f);mark.age=entry.value("age",0.0f);
                // A mark with length: its other end where the same line, moved by `stretch`, meets the same shape.
                if(entry.contains("stretch")) {
                    const Vec3 stretch=vec(entry.at("stretch"));
                    const auto end=skin.cast({from[0]+stretch[0],from[1]+stretch[1],from[2]+stretch[2]},toward);
                    if(end&&end->shape==hit->shape){mark.to=end->bind;record["worldEnd"]=list(end->world);}
                    else {record["landed"]=false;++missed;laid.push_back(record);continue;}
                }
                paint.marks.push_back(mark);
            }
            laid.push_back(record);
        }

        const auto size=scenario.value("size",std::vector<std::uint32_t>{1024,1024});
        gore::Renderer renderer(size.at(0),size.at(1),software);
        renderer.load(actor);
        if(scenario.contains("flesh")) {
            const auto& flesh=scenario.at("flesh");
            renderer.flesh(scenarioPath.parent_path()/flesh.at("meat").get<std::string>(),scenarioPath.parent_path()/flesh.at("collar").get<std::string>());
        }
        renderer.paint(paint);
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
        json report{{"scenario",scenarioPath.filename().string()},{"software",software},{"paint",laid},{"images",images},
            {"body",{{"low",list(skin.low)},{"high",list(skin.high)}}}};
        std::ofstream(out/"report.json")<<report.dump(1)<<'\n';
        std::printf("%zu images, %zu marks, %zu holes, %zu missed, %zu changed -> %s\n",images.size(),paint.marks.size(),paint.holes.size(),missed,changed,out.string().c_str());
        return missed?2:changed?3:0;
    }
}

int main(int argc,char** argv) {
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
