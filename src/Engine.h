#pragma once
#include "Actor.h"
#include <array>
#include <cstddef>
#include <vector>

namespace RE { class Actor; class NiAVObject; class TESObjectCELL; }

// What SCISSORS' own logic is handed in place of the game's objects. SCISSORS
// passes an actor and his shapes around by pointer and asks the engine about
// them only through its seams: its paint owner's functions (Renderer.cpp
// provides them) and decals' posed-skin queries (provided here, on the cooked
// actor, with SCISSORS' own triangle search). The objects below are blocks of
// memory that only carry an identity, a reference count, a shape's parent (his
// root) and a wound bone's world transform; nothing in them is an engine object, and no engine function may be called on them.
//
// One actor at a time; one thread.
namespace gore::engine {
    // The actor outlives its use here.
    void load(const Actor& actor);
    [[nodiscard]] RE::Actor& actor();
    // His 3D: the root every skin search starts from.
    [[nodiscard]] RE::NiAVObject* root();
    [[nodiscard]] RE::NiAVObject* object(std::size_t shape);
    // The cooked shape an object stands for, or -1.
    [[nodiscard]] int shapeOf(const RE::NiAVObject* object);
    [[nodiscard]] const Shape& shape(std::size_t index);
    [[nodiscard]] std::size_t shapes();
    // The cell he stands in: an identity, as he is.
    [[nodiscard]] RE::TESObjectCELL* cell();
    // The game's own decals SCISSORS asked for (decals::place), which the lab
    // records and does not draw: where, how long, and whether on his skin.
    struct Placed {std::array<float,3> position{};float length{};bool skinned{};};
    [[nodiscard]] const std::vector<Placed>& placed();
    void forget();
}
