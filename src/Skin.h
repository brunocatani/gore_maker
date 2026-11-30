#pragma once
#include "Actor.h"
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

// The actor's skin as his pose holds it, on the CPU: where a line through the
// scene meets it, and that place in the hit shape's bind space, which is where
// SCISSORS keeps paint (it stays on the skin however he moves).
namespace gore {
    using Vec3=std::array<float,3>;
    struct SkinHit {
        std::uint32_t shape{};
        float distance{};       // from the line's start, game units
        Vec3 world{},bind{};
        Vec3 normal{};          // the triangle's, world, toward the line's start
        // Carries a world direction into the shape's bind space at this point
        // (the inverse of the blended bone rotation there), 3 rows of 3.
        std::array<float,9> toBind{};
        [[nodiscard]] Vec3 bindDirection(const Vec3& world) const;
    };
    class Skin {
    public:
        // The actor outlives the skin.
        explicit Skin(const Actor& actor);
        // The first skin the line from `from` along `direction` meets, on any shape.
        [[nodiscard]] std::optional<SkinHit> cast(const Vec3& from,const Vec3& direction) const;
        // The box round the posed body, for framing a camera.
        Vec3 low{},high{};
    private:
        struct Posed {const Shape* shape{};std::vector<Shape::Vertex> vertices;std::vector<Vec3> world;std::vector<Rows> palette;};
        std::vector<Posed> _shapes;
    };
}
