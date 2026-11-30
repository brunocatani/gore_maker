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
// 2. SCISSORS' paint, drawn by SCISSORS' own code (SurfacePaintDraw.h) and
//    shaders: what it writes into the G-buffer is what it writes in game.
// 3. A light: one sun and an ambient term. An approximation of the game's
//    lighting; the G-buffer views show the exact part alone.
//
// Thread model: one thread; the object owns its D3D11 device.
namespace gore {
    // A camera circling `target` (game units), in degrees: yaw 0 looks at the
    // body's front (from +Y), positive yaw moves the eye round toward his
    // right side (+X); pitch raises the eye.
    struct Camera {std::string name;std::array<float,3> target{};float yaw{},pitch{},distance{150.0f},fov{35.0f};};
    // Paint as the paint shaders take it, in a shape's bind space (the stored
    // vertex positions). age: seconds since it was laid.
    struct Mark {std::uint32_t shape{},kind{};std::array<float,3> from{},to{};float radius{},strength{},age{};};
    struct Hole {std::uint32_t shape{},profile{};std::array<float,3> centre{},into{},across{};float radiusAcross{},radiusSide{},depth{},ragged{},age{};};
    struct Paint {std::vector<Mark> marks;std::vector<Hole> holes;};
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
        void paint(const Paint& paint);
        void render(const Camera& camera);
        void save(View view,const std::filesystem::path& png);
    private:
        struct Impl;
        std::unique_ptr<Impl> _impl;
    };
}
