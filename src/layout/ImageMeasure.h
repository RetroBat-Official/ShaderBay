#pragma once

#include "Api.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace shaderlayer
{
    // 32-bit pixels owned by someone else, in lines of stride pixels. The highest byte is ignored.
    struct PixelView
    {
        const uint32_t* data = nullptr;
        int width = 0;
        int height = 0;
        int stride = 0;
    };

    // The emulated image, in the window of the game.
    struct Measure
    {
        int left = 0;
        int top = 0;
        int width = 0;
        int height = 0;
        int pixelSize = 0; // 0: unknown, because the picture is too plain, smoothed or not enlarged

        bool SameArea(const Measure& other) const
        {
            return left == other.left && top == other.top && width == other.width && height == other.height;
        }
        bool IsInside(const Measure& other) const
        {
            return left >= other.left && top >= other.top && left + width <= other.left + other.width
                && top + height <= other.top + other.height;
        }
        bool operator==(const Measure&) const = default;
    };

    // What is not pure black in a window. The games that draw pure black hide the borders of their image.
    struct Drawing
    {
        int windowWidth = 0;
        int windowHeight = 0;
        int left = 0;
        int top = 0;
        int width = 0; // 0: nothing is drawn
        int height = 0;

        // How many pixels differ from the previous one, for every column and row of the area. The
        // first and the last values are the changes at its borders.
        std::vector<int> columns;
        std::vector<int> rows;
    };
    Drawing FindDrawing(const PixelView& window);

    // Finds a centered image that fills the drawing. Nothing if there is none.
    std::optional<Measure> MeasureImage(const Drawing& drawing);

    // Places of the video modes of a machine in a window: centered, and enlarged as much as
    // possible by a whole number.
    std::vector<Measure> PlaceModes(const std::vector<ShaderMode>& modes, int windowWidth, int windowHeight);

    // Finds the mode that explains the drawing. The current one is kept while nothing contradicts
    // it. Without checkPixels, only the place of the drawing counts, for the smoothed images.
    std::optional<Measure> FindMode(const Drawing& drawing, const std::vector<Measure>& modes,
        const std::optional<Measure>& current, bool checkPixels);

    // Turns the measures made one after the other into a stable result.
    class MeasureFilter
    {
    public:
        // With a pixel size, the images whose pixels cannot be measured are accepted too.
        explicit MeasureFilter(bool pixelSizeKnown) : m_pixelSizeKnown(pixelSizeKnown) { }

        // Returns true if the result changed. isMode: the measure comes from FindMode.
        bool Add(const std::optional<Measure>& measure, bool isMode = false);
        const std::optional<Measure>& Result() const { return m_result; }

    private:
        bool IsRealShrink(const Measure& measure, bool isMode) const;

        bool m_pixelSizeKnown;
        int m_repeats = 0; // measures equal to the last one, without any failure between them
        std::optional<Measure> m_last;
        std::optional<Measure> m_result;
    };

    // Largest rectangle of this shape in the middle of an area.
    struct Area
    {
        int left = 0;
        int top = 0;
        int width = 0;
        int height = 0;
    };
    Area FitShape(const Area& area, double aspect);

    // Keeps at least this space on each side, and at least half of the area.
    Area AddMargin(const Area& area, int margin, double aspect);
}
