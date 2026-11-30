#include "Scenario.h"
#include "Hits.h"
#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <vector>

namespace gore::scenario {
    namespace {
        Vec3 vec(const json& value) {return {value.at(0).get<float>(),value.at(1).get<float>(),value.at(2).get<float>()};}
        json list(const Vec3& v) {return json::array({v[0],v[1],v[2]});}
        float length(const Vec3& v) {return std::sqrt(v[0]*v[0]+v[1]*v[1]+v[2]*v[2]);}
        std::uint32_t nameIn(const std::string& name,std::initializer_list<const char*> names,const char* what) {
            std::uint32_t index{};
            for(const char* candidate:names){if(name==candidate)return index;++index;}
            std::string all;
            for(const char* candidate:names){all+=all.empty()?"":", ";all+=candidate;}
            throw std::runtime_error("unknown "+std::string(what)+" '"+name+"' (one of: "+all+")");
        }
    }

    bool lay(const json& entry,const Actor& actor,const Skin& skin,Renderer& renderer,json& record) {
        const std::string type=entry.at("type").get<std::string>();
        const Vec3 from=vec(entry.at("from")),toward=vec(entry.at("toward"));
        record=json{{"type",type}};
        const auto met=skin.cast(from,toward);
        if(!met){record["landed"]=false;return false;}
        record["landed"]=true;record["shape"]=actor.shapes[met->shape].name;record["world"]=list(met->world);
        if(type=="hit") {
            // A whole hit, as the game hands one to SCISSORS: its blood code finds the
            // skin, plans the wound and lays everything a hit of that kind lays.
            hits::Described hit;
            hit.cause=entry.value("cause","ballistic");
            hit.point=met->world;hit.normal=met->normal;
            // travel: the way the round or the weapon moves, when that is not the line it is aimed along (a slash).
            const Vec3 travel=entry.contains("travel")?vec(entry.at("travel")):toward;
            // speed: metres a second; SCISSORS reads travel in game units a second.
            const float speed=entry.value("speed",300.0f)*69.99f/length(travel);
            hit.velocity={travel[0]*speed,travel[1]*speed,travel[2]*speed};
            hit.stroke=entry.value("stroke","unknown");hit.phase=entry.value("phase","contact");hit.depth=entry.value("depth",0.0f);
            if(entry.contains("across"))hit.edge=vec(entry.at("across"));
            hit.bladeWidth=entry.value("bladeWidth",0.0f);hit.bladeThickness=entry.value("bladeThickness",0.0f);
            if(entry.contains("stretch")) {
                // A swing: its path runs to where the same line, moved by `stretch`, meets the skin.
                const Vec3 stretch=vec(entry.at("stretch"));
                const auto end=skin.cast({from[0]+stretch[0],from[1]+stretch[1],from[2]+stretch[2]},toward);
                if(!end){record["landed"]=false;return false;}
                hit.swung=true;hit.swingEnd=end->world;hit.swingSeconds=entry.value("swingSeconds",0.15f);
                record["worldEnd"]=list(end->world);
            }
            hit.damage=entry.value("damage",30.0f);hit.range=entry.value("range",0.0f);
            hit.spot=entry.value("spot","torso");hit.handgun=entry.value("handgun",false);
            if(entry.contains("round")) {
                hit.roundKnown=true;hit.diameter=entry.at("round").at("diameter").get<float>();hit.energy=entry.at("round").at("energy").get<float>();
            }
            const auto outcome=hits::strike(hit);
            record["cause"]=hit.cause;record["wound"]=outcome.wound;record["family"]=outcome.family;record["spray"]=outcome.spray;
            record["onSkin"]=outcome.onSkin;record["exits"]=outcome.exits;record["grazes"]=outcome.grazes;record["stays"]=outcome.stays;
            if(outcome.exits)record["exit"]=list(outcome.exit);
            return true;
        }
        const float radius=entry.at("radius").get<float>(),strength=entry.value("strength",1.0f);
        if(type=="trail") {
            // A run's trail: one mark on the hit shape, to where the same line, moved by `stretch`, meets that shape.
            const Vec3 stretch=vec(entry.at("stretch"));
            const auto end=skin.cast({from[0]+stretch[0],from[1]+stretch[1],from[2]+stretch[2]},toward);
            if(!end||end->shape!=met->shape){record["landed"]=false;return false;}
            renderer.trail(met->shape,met->bind,end->bind,radius,strength);
            record["worldEnd"]=list(end->world);
            return true;
        }
        Lay paint;
        paint.kind=static_cast<Lay::Kind>(nameIn(type,{"blood","bruise","flush","speckle","burn","hole"},"paint type"));
        paint.point=met->world;paint.radius=radius;paint.strength=strength;
        if(paint.kind==Lay::Kind::Hole) {
            const float along=length(toward);
            paint.into={toward[0]/along,toward[1]/along,toward[2]/along};
            paint.across=entry.contains("across")?vec(entry.at("across")):Vec3{0.0f,0.0f,1.0f};
            paint.profile=nameIn(entry.value("profile","bulletEntry"),{"bulletEntry","bulletExit","crater","slit","split","laserBurn","plasmaBurn"},"hole profile");
            paint.radiusSide=entry.value("radiusSide",radius);paint.depth=entry.value("depth",2.0f);paint.ragged=entry.value("ragged",0.25f);
        }
        renderer.lay(paint);
        return true;
    }

    Played play(const json& entries,const Actor& actor,const Skin& skin,Renderer& renderer) {
        Played played;
        std::vector<std::size_t> order(entries.size());
        for(std::size_t i=0;i<order.size();++i){order[i]=i;played.laid.push_back(nullptr);}
        const auto ageOf=[&](std::size_t i){return entries[i].value("age",0.0f);};
        std::stable_sort(order.begin(),order.end(),[&](std::size_t a,std::size_t b){return ageOf(a)>ageOf(b);});
        float ago=order.empty()?0.0f:ageOf(order.front());
        hits::at(ago);
        for(const std::size_t index:order) {
            if(ageOf(index)<ago){hits::advance(ago,ageOf(index));ago=ageOf(index);}
            json record;
            if(!lay(entries[index],actor,skin,renderer,record))++played.missed;
            played.laid[index]=record;
        }
        if(ago>0.0f)hits::advance(ago,0.0f);
        return played;
    }
}
