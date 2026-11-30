#pragma once
#include <cstdint>
#include <filesystem>

// Comparing a rendered image with its approved reference.
namespace gore {
    struct Difference {
        bool comparable{};      // both read, same size
        std::uint64_t pixels{},differing{};
        std::uint32_t worst{};  // the largest channel difference, of 255
        [[nodiscard]] double share() const {return pixels?static_cast<double>(differing)/static_cast<double>(pixels):1.0;}
    };
    // A pixel differs when a colour channel is more than `tolerance` (of 255)
    // apart. Where any differ, `marked` is written: the image, dimmed, with
    // the differing pixels in magenta.
    Difference compare(const std::filesystem::path& image,const std::filesystem::path& reference,std::uint32_t tolerance,const std::filesystem::path& marked);
}
