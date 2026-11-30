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
struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11Texture2D;
namespace gore {
    // A camera circling `target` (game units), in degrees: yaw 0 looks at the
    // body's front (from +Y), positive yaw moves the eye round toward his
    // right side (+X); pitch raises the eye.
    struct Camera {std::string name;std::array<float,3> target{};float yaw{},pitch{},distance{150.0f},fov{35.0f};};
    // The line of sight through a pixel of a width x height picture taken by the camera.
    struct Ray {std::array<float,3> origin{},direction{};};
    [[nodiscard]] Ray rayThrough(const Camera& camera,float width,float height,float x,float y);
    // Paint laid by SCISSORS' own laying code, as a hit lays it: at a point on
    // the skin (the actor's frame, game units), on every shape SCISSORS finds
    // within reach there, at the paint clock's moment. A hole opens along
    // `into` (into the body), `radius` wide along `across` and `radiusSide`
    // across it; profile: SCISSORS' HoleProfile.
    struct Lay {
        enum class Kind : std::uint32_t {Soak,Bruise,Flush,Speckle,Burn,Hole};
        Kind kind{};
        std::array<float,3> point{},into{},across{};
        float radius{},strength{1.0f};
        float radiusSide{},depth{},ragged{};std::uint32_t profile{};
    };
    // The paint clock: now is this many seconds before the lab's zero moment (after it when negative).
    // Paint is laid at the clock's moment and drawn as old as the clock has moved on since.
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
        void trail(std::size_t shape,const std::array<float,3>& from,const std::array<float,3>& to,float radius,float strength);
        // What each shape holds now.
        struct Painted {std::size_t shape{},marks{},holes{};};
        [[nodiscard]] std::vector<Painted> painted() const;
        void render(const Camera& camera);
        void save(View view,const std::filesystem::path& png);
        // For a window: the picture's size follows it, and the last render's view is copied into its back buffer (R8G8B8A8, the same size).
        void resize(std::uint32_t width,std::uint32_t height);
        void present(View view,ID3D11Texture2D* backBuffer);
        [[nodiscard]] ID3D11Device* device() const;
        [[nodiscard]] ID3D11DeviceContext* context() const;
    private:
        struct Impl;
        std::unique_ptr<Impl> _impl;
    };
}
