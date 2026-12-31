#pragma once

#include "layout/ImageMeasure.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>

namespace shaderlayer
{
    // Largest rectangle of this shape in the transparent opening at the middle of a picture.
    // Nothing if the middle is not transparent, or if the opening is very small.
    std::optional<Area> FitOpening(const PixelView& picture, double aspect);

    struct Picture
    {
        int width = 0;
        int height = 0;
        std::vector<uint32_t> pixels; // BGRA

        PixelView View() const { return { pixels.data(), width, height, width }; }
    };

    // Largest rectangle of this shape in the opening of a picture stretched to a size.
    std::optional<Area> FitStretchedOpening(const PixelView& picture, int width, int height, double aspect);

    // Throws on failure. COM must be available on this thread, see core/Com.h.
    Picture LoadPicture(const std::filesystem::path& path);
}
