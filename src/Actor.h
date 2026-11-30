#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// A cooked actor (tools/cook_actor.py): skinned shapes whose vertex records
// are in the game's packed layout, so SCISSORS' paint shaders read them as
// they read the game's own vertex buffers.
namespace gore {
    // A transform as 3 rows of 4: rotation, then translation in the fourth column. Game units.
    using Rows=std::array<float,12>;
    Rows compose(const Rows& a,const Rows& b);  // a after b
    std::array<float,3> apply(const Rows& m,const std::array<float,3>& p);

    struct Bone {std::string name;Rows world{},skinToBone{};};
    // What blood does on the shape, as SCISSORS' SurfaceClass names it.
    enum class Surface : std::uint8_t {Skin,Absorbent,Hard};
    struct Shape {
        std::string name,material;
        Surface surface{};
        std::uint64_t desc{};       // the game's vertex descriptor of `vertices`
        std::uint32_t stride{},vertexCount{};
        std::vector<std::byte> vertices;
        std::vector<std::uint16_t> indices;
        std::vector<Bone> bones;
        std::vector<std::byte> baseColour;  // PNG; empty: none
        // Decoded from the records.
        struct Vertex {std::array<float,3> bind{},normal{},tangent{};std::array<float,4> weight{};std::array<std::uint8_t,4> bone{};};
        [[nodiscard]] Vertex vertex(std::uint32_t index) const;
        // The bone palette of the pose the bones hold: each bone's world times its skin-to-bone.
        [[nodiscard]] std::vector<Rows> palette() const;
        // A vertex as that palette poses it, the way the skinning shader does.
        [[nodiscard]] std::array<float,3> posed(const Vertex& v,const std::vector<Rows>& palette) const;
    };
    // skeleton: the race's bones in their rest pose, by name (skinToBone unused); empty when the actor was cooked without one.
    struct Actor {std::vector<Shape> shapes;std::vector<Bone> skeleton;};
    // Throws std::runtime_error with a readable reason.
    Actor loadActor(const std::filesystem::path& json);
}
