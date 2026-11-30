#pragma once
#include "Actor.h"
#include "Renderer.h"
#include "Skin.h"
#include <nlohmann/json.hpp>
#include <cstddef>

// A scenario's paint entries, and laying them. One entry is one thing done to
// the actor: a piece of paint named outright (blood, bruise, flush, speckle,
// burn, hole, trail) or a whole hit SCISSORS plans itself. Each is aimed as a
// line from a point along a direction (the actor's frame, game units), and
// lands where that line first meets his skin. The command line plays a file's
// entries; the window lays the same entries one click at a time, so what is
// clicked there can be saved and played again.
namespace gore::scenario {
    using json=nlohmann::json;
    // One entry at the lab's moment. record: where it landed and, for a hit,
    // what SCISSORS made of it. False when it met no skin.
    bool lay(const json& entry,const Actor& actor,const Skin& skin,Renderer& renderer,json& record);
    // Every entry at its own moment (age: seconds ago), oldest first, with
    // SCISSORS' update run through the time between and up to now.
    struct Played {json laid=json::array();std::size_t missed{};};
    Played play(const json& entries,const Actor& actor,const Skin& skin,Renderer& renderer);
}
