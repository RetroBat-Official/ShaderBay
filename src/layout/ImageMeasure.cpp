#include "layout/ImageMeasure.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <vector>

namespace
{
    using namespace shaderlayer;

    constexpr uint32_t ColorMask = 0x00FFFFFF;

    // A smaller picture is a part of the image, such as a message on a black screen.
    constexpr int MinWidth = 256;
    constexpr int MinHeight = 200;

    constexpr int MaxOffCenter = 2;

    constexpr int MaxPixelSize = 16;

    // With fewer positions where the color changes, any size could match by chance.
    constexpr int MinPositions = 12;

    // Part of the color changes that must be on the grid. The others can be a torn image, or a
    // message that the emulator writes over it.
    constexpr double OnGrid = 0.98;

    // A narrower image is accepted when it has at most this part of the width, this many times in a row.
    constexpr double MaxShrink = 0.85;
    constexpr int ShrinkRepeats = 5;

    // The same for a known mode, that the drawing must fill exactly.
    constexpr int ModeShrinkRepeats = 3;

    // Largest size of a block that explains where the colors change. 0 if unknown.
    // The borders of the area are always on the grid: they prove nothing.
    int BlockSize(const std::vector<int>& changes)
    {
        const int length = static_cast<int>(changes.size()) - 1;
        long long total = 0;
        int positions = 0;
        for (int i = 1; i < length; ++i)
        {
            total += changes[i];
            positions += changes[i] > 0;
        }
        if (positions < MinPositions)
            return 0;

        for (int size = MaxPixelSize; size > 1; --size)
        {
            if (length % size != 0)
                continue;
            long long onGrid = 0;
            for (int i = size; i < length; i += size)
                onGrid += changes[i];
            if (onGrid >= total * OnGrid)
                return size;
        }
        return 0;
    }

    // Counts the changes, from this offset to the first line of the grid. Returns the positions.
    int CountOnGrid(const std::vector<int>& changes, int offset, int size, long long& total, long long& onGrid)
    {
        int positions = 0;
        total = 0;
        onGrid = 0;
        for (size_t i = 0; i < changes.size(); ++i)
        {
            if (changes[i] == 0)
                continue;
            ++positions;
            total += changes[i];
            if ((offset + static_cast<int>(i)) % size == 0)
                onGrid += changes[i];
        }
        return positions;
    }

    // The drawing is inside the mode, and its colors only change on the borders of its pixels.
    bool Explains(const Measure& mode, const Drawing& drawing, bool checkPixels)
    {
        const Measure drawn{ drawing.left, drawing.top, drawing.width, drawing.height, 0 };
        if (!drawn.IsInside(mode))
            return false;
        if (!checkPixels || mode.pixelSize == 0)
            return true;

        long long columns = 0;
        long long columnsOnGrid = 0;
        long long rows = 0;
        long long rowsOnGrid = 0;
        const int positions = CountOnGrid(drawing.columns, drawing.left - mode.left, mode.pixelSize, columns, columnsOnGrid)
            + CountOnGrid(drawing.rows, drawing.top - mode.top, mode.pixelSize, rows, rowsOnGrid);
        return positions >= MinPositions && columnsOnGrid >= columns * OnGrid && rowsOnGrid >= rows * OnGrid;
    }
}

namespace shaderlayer
{
    Drawing FindDrawing(const PixelView& window)
    {
        const auto isDrawn = [](uint32_t pixel) { return (pixel & ColorMask) != 0; };

        int left = window.width;
        int right = -1;
        int top = window.height;
        int bottom = -1;
        for (int y = 0; y < window.height; ++y)
        {
            const uint32_t* line = window.data + static_cast<size_t>(y) * window.stride;
            const uint32_t* end = line + window.width;
            const uint32_t* first = std::find_if(line, end, isDrawn);
            if (first == end)
                continue;
            const uint32_t* last = end - 1;
            while (!isDrawn(*last))
                --last;
            left = std::min(left, static_cast<int>(first - line));
            right = std::max(right, static_cast<int>(last - line));
            top = std::min(top, y);
            bottom = y;
        }

        Drawing drawing;
        drawing.windowWidth = window.width;
        drawing.windowHeight = window.height;
        if (right < 0)
            return drawing;
        drawing.left = left;
        drawing.top = top;
        drawing.width = right - left + 1;
        drawing.height = bottom - top + 1;
        drawing.columns.resize(drawing.width + 1);
        drawing.rows.resize(drawing.height + 1);

        const uint32_t* above = nullptr;
        for (int y = 0; y < drawing.height; ++y)
        {
            const uint32_t* line = window.data + static_cast<size_t>(top + y) * window.stride + left;
            drawing.columns.front() += isDrawn(line[0]);
            for (int x = 1; x < drawing.width; ++x)
                drawing.columns[x] += ((line[x] ^ line[x - 1]) & ColorMask) != 0;
            drawing.columns.back() += isDrawn(line[drawing.width - 1]);

            int count = 0;
            for (int x = 0; x < drawing.width; ++x)
                count += ((line[x] ^ (above != nullptr ? above[x] : 0)) & ColorMask) != 0;
            drawing.rows[y] = count;
            above = line;
        }
        drawing.rows.back() = static_cast<int>(std::count_if(above, above + drawing.width, isDrawn));
        return drawing;
    }

    std::optional<Measure> MeasureImage(const Drawing& drawing)
    {
        const int right = drawing.windowWidth - drawing.left - drawing.width;
        const int bottom = drawing.windowHeight - drawing.top - drawing.height;
        if (drawing.width < MinWidth || drawing.height < MinHeight
            || std::abs(drawing.left - right) > MaxOffCenter || std::abs(drawing.top - bottom) > MaxOffCenter)
            return std::nullopt;
        return Measure{ drawing.left, drawing.top, drawing.width, drawing.height, std::min(BlockSize(drawing.columns), BlockSize(drawing.rows)) };
    }

    std::vector<Measure> PlaceModes(const std::vector<ShaderMode>& modes, int windowWidth, int windowHeight)
    {
        std::vector<Measure> places;
        for (const ShaderMode& mode : modes)
        {
            const int size = std::min(windowWidth / mode.width, windowHeight / mode.height);
            if (size < 1)
                continue; // larger than the window
            const int width = mode.width * size;
            const int height = mode.height * size;
            places.push_back({ (windowWidth - width) / 2, (windowHeight - height) / 2, width, height, size });
        }
        // Large pixels are always on the grid of smaller ones, so they are tried first. Then the
        // smallest area: a larger one is found as soon as something is drawn in it.
        std::sort(places.begin(), places.end(), [](const Measure& a, const Measure& b)
        {
            return a.pixelSize != b.pixelSize ? a.pixelSize > b.pixelSize : a.width * a.height < b.width * b.height;
        });
        return places;
    }

    std::optional<Measure> FindMode(const Drawing& drawing, const std::vector<Measure>& modes,
        const std::optional<Measure>& current, bool checkPixels)
    {
        if (modes.empty() || drawing.width == 0)
            return std::nullopt;

        const bool keep = current && Explains(*current, drawing, checkPixels);
        for (const Measure& mode : modes)
        {
            if (!Explains(mode, drawing, checkPixels))
                continue;
            if (!keep)
                return mode;
            // A mode inside the current one must be filled exactly.
            if (mode.pixelSize == current->pixelSize && !mode.SameArea(*current) && mode.IsInside(*current)
                && mode.SameArea({ drawing.left, drawing.top, drawing.width, drawing.height }))
                return mode;
        }
        return keep ? current : std::nullopt;
    }

    // Many games draw pure black, like the surroundings of the image. The measure then only sees the
    // other objects, which can be centered by chance. A smaller area proves nothing by itself.
    bool MeasureFilter::IsRealShrink(const Measure& measure, bool isMode) const
    {
        const bool sameGrid = measure.pixelSize == 0 || m_result->pixelSize == 0 || measure.pixelSize % m_result->pixelSize == 0;
        if (!measure.IsInside(*m_result) || !sameGrid)
            return true;
        if (isMode)
            return m_repeats >= ModeShrinkRepeats;
        // A video mode with fewer lines would be enlarged more. One with fewer columns is much
        // narrower, and its area stays the same when the objects move.
        return measure.height == m_result->height && measure.width <= m_result->width * MaxShrink && m_repeats >= ShrinkRepeats;
    }

    bool MeasureFilter::Add(const std::optional<Measure>& measure, bool isMode)
    {
        // A plain picture gives no information.
        if (measure && measure->pixelSize == 0 && !m_pixelSizeKnown)
            return false;
        if (!measure)
        {
            m_repeats = 0;
            return false;
        }

        // Twice at least, so that a change in progress is ignored.
        m_repeats = m_last == measure ? m_repeats + 1 : 1;
        m_last = measure;
        if (m_repeats < 2 || m_result == measure)
            return false;

        if (m_result && m_result->SameArea(*measure))
        {
            // A plain picture can give too large a size: keep the smallest one.
            if (!isMode && (measure->pixelSize == 0 || (m_result->pixelSize != 0 && measure->pixelSize >= m_result->pixelSize)))
                return false;
        }
        else if (m_result && !IsRealShrink(*measure, isMode))
            return false;

        m_result = measure;
        return true;
    }

    Area AddMargin(const Area& area, int margin, double aspect)
    {
        margin = std::min(margin, std::min(area.width, area.height) / 4);
        if (margin <= 0)
            return area;
        return FitShape({ area.left + margin, area.top + margin, area.width - 2 * margin, area.height - 2 * margin }, aspect);
    }

    Area FitShape(const Area& area, double aspect)
    {
        Area fit = area;
        if (area.width > area.height * aspect)
            fit.width = std::max(1, static_cast<int>(std::lround(area.height * aspect)));
        else
            fit.height = std::max(1, static_cast<int>(std::lround(area.width / aspect)));
        fit.left += (area.width - fit.width) / 2;
        fit.top += (area.height - fit.height) / 2;
        return fit;
    }
}
