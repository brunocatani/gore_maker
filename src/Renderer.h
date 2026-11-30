#pragma once
#include "Actor.h"
#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

// The lab's renderer: a small deferred renderer built to the contract
// SCISSORS' surface paint draws against in game.
//
// 1. G-buffer: albedo (R8G8B8A8_UNORM_SRGB), normal (R16G16_UNORM), material
//    and specular (R8G8B8A8_UNORM) and a D24S8 depth, the game's own formats.
//    The base shading of a body is the lab's own and only an approximation.
// 2. SCISSORS' paint, laid by SCISSORS' own code (SurfacePaintLay.h) and
//    drawn by it (SurfacePaintDraw.h) with its shaders: what it writes into
//    the G-buffer is what it writes in game.
// 3. A light: one sun and an ambient term. An approximation of the game's
//    lighting; the G-buffer views show the exact part alone.
//
// Thread model: one thread; the object owns its D3D11 device.
namespace gore {
    // A camera circling `target` (game units), in degrees: yaw 0 looks at the
    // body's front (from +Y), positive yaw moves the eye round toward his
    // right side (+X); pitch raises the eye.
    struct Camera {std::string name;std::array<float,3> target{};float yaw{},pitch{},distance{150.0f},fov{35.0f};};
    // Paint laid by SCISSORS' own laying code, as a hit lays it: at a point on
    // the skin (the actor's frame, game units), on every shape SCISSORS finds
    // within reach there. age: seconds since it was laid. A hole opens along
    // `into` (into the body), `radius` wide along `across` and `radiusSide`
    // across it; profile: SCISSORS' HoleProfile.
    struct Lay {
        enum class Kind : std::uint32_t {Soak,Bruise,Flush,Speckle,Burn,Hole};
        Kind kind{};
        std::array<float,3> point{},into{},across{};
        float radius{},strength{1.0f},age{};
        float radiusSide{},depth{},ragged{};std::uint32_t profile{};
    };
    // The paint clock: what SCISSORS lays from now on was laid this many seconds ago.
    void laidAgo(float seconds);
    enum class View : std::uint32_t {Lit,Albedo,Normal,Gloss,Specular};
    class Renderer {
    public:
        // software: the WARP rasteriser, whose images do not change with the GPU or its driver.
        Renderer(std::uint32_t width,std::uint32_t height,bool software);
        ~Renderer();
        Renderer(const Renderer&)=delete;Renderer& operator=(const Renderer&)=delete;
        // The actor outlives the renderer's use of it.
        void load(const Actor& actor);
        // The game's flesh textures that line wound cavities (the human meat
        // cap's and collar's diffuse DDS), read as sRGB as the game's own
        // views of them are. Without them cavities keep SCISSORS' flat colours.
        void flesh(const std::filesystem::path& meat,const std::filesystem::path& collar);
        void clearPaint();
        void lay(const Lay& lay);
        // One blood mark from `from` to `to` in a shape's bind space, as a run's trail lays it.
        void trail(std::size_t shape,const std::array<float,3>& from,const std::array<float,3>& to,float radius,float strength,float age);
        // What each shape holds now.
        struct Painted {std::size_t shape{},marks{},holes{};};
        [[nodiscard]] std::vector<Painted> painted() const;
        void render(const Camera& camera);
        void save(View view,const std::filesystem::path& png);
    private:
        struct Impl;
        std::unique_ptr<Impl> _impl;
    };
}
