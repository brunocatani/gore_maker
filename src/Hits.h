#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

// Hits on the lab's actor, run through SCISSORS' own blood code (Blood.cpp):
// it finds the hit's place on the skin, plans its wound, and its game-thread
// update opens, soaks and marks it. The lab describes each hit where the game
// reads it from the engine.
//
// The SCISSORS modules that blood calls and the lab does not run yet (the
// game's decals, pools, world stains, weapon blood, the gore models inside a
// crater) are
// answered here: what they were asked is counted for the report, and nothing
// of them is drawn. Blood running down the body is SCISSORS' own (BodyRuns.cpp).
//
// Time is the lab's: a moment is so many seconds before the lab's zero moment
// (after it when negative). at() sets it, a hit happens at it, and advance()
// runs SCISSORS' update frame by frame from one moment to a later one, so
// blood runs, bleeds and dries as long as the caller says.
namespace gore::hits {
    // A hit as the game's hit data describes one. point: where it struck
    // (on or just outside the skin); velocity: the round's or the blow's
    // travel, game units a second; normal: out of the body there.
    struct Described {
        std::string cause{"ballistic"};     // one of SCISSORS' causes (blood::kCauses)
        std::array<float,3> point{},velocity{},normal{};
        float damage{30.0f};                // health damage, which sizes the blood
        float range{};                      // from the attacker across the ground, game units (0: unknown)
        std::string spot{"torso"};          // torso, head or limb: the body part the engine names
        bool handgun{};
        // The round, when the calibre registry knows it: diameter in inches, energy in ft lb.
        bool roundKnown{};float diameter{},energy{};
        // A blade or a blow of SCISSORS' physical melee, as its strike says how it met him.
        std::string stroke{"unknown"};      // unknown, pierce, slash or flat
        std::string phase{"contact"};       // contact, deep, skewer, entry or draw
        float depth{};                      // an insertion: the tip past the entry, game units
        std::array<float,3> edge{};         // across the blade's edges (its width)
        float bladeWidth{},bladeThickness{};
        // A swing's path over him, from the hit to where it left: its cut is laid along it.
        bool swung{};std::array<float,3> swingEnd{};float swingSeconds{0.15f};
    };
    // What SCISSORS made of it.
    struct Outcome {
        bool wound{};                       // false: it leaves no wound and no blood
        std::string family,spray;           // the wound art family and spatter kind planned
        bool onSkin{},exits{},grazes{},stays{};
        std::array<float,3> point{},exit{};
    };
    // Once, before the first hit.
    void start();
    // SCISSORS' developer setting CraterMeshCuts (off in game unless set): a crater also takes the skin out of the mesh.
    void craterCuts(bool on);
    // The lab's moment, and setting it without running the time between.
    [[nodiscard]] float moment();
    void at(float secondsAgo);
    // One hit at the lab's moment, then the update that lays it.
    Outcome strike(const Described& hit);
    // The frames between two moments (from >= to); the lab's moment is `to` afterwards.
    void advance(float from,float to);
    // Everything blood holds is dropped, and the counts with it.
    void clear();
    // What the modules the lab does not run were asked since start.
    struct Asked {
        std::uint32_t decals{},poolWounds{},worldStains{},goreInsides{},weaponWounds{};
        float poolVolume{};
    };
    [[nodiscard]] Asked asked();
}
