// Tests of the measures, on pictures made in memory.

#include "core/Com.h"
#include "layout/Bezel.h"
#include "layout/ImageMeasure.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <random>

using namespace shaderlayer;

namespace
{
    int g_failures = 0;

    void Expect(bool condition, const char* text, int line)
    {
        if (!condition)
        {
            ++g_failures;
            std::printf("FAILED line %d: %s\n", line, text);
        }
    }
#define EXPECT(condition) Expect((condition), #condition, __LINE__)

    constexpr uint32_t Opaque = 0xFF000000;
    constexpr uint32_t ImageBlack = 0xFF010101; // the emulator does not draw pure black

    // A window with a centered image of random pixels. lit: part of them that are not black.
    // bands: black lines at the top and at the bottom of the game, drawn as pure black.
    Picture Window(int width, int height, int columns, int rows, int size, double lit = 1, int bands = 0)
    {
        Picture picture{ width, height, std::vector<uint32_t>(static_cast<size_t>(width) * height, Opaque) };
        std::mt19937 random(1);
        const int left = (width - columns * size) / 2;
        const int top = (height - rows * size) / 2;
        for (int row = bands; row < rows - bands; ++row)
        {
            for (int column = 0; column < columns; ++column)
            {
                const uint32_t value = random();
                const uint32_t color = (random() % 10000) < lit * 10000 ? (value | Opaque | 0x010101) : ImageBlack;
                for (int y = 0; y < size; ++y)
                    for (int x = 0; x < size; ++x)
                        picture.pixels[static_cast<size_t>(top + row * size + y) * width + left + column * size + x] = color;
            }
        }
        return picture;
    }

    std::optional<Measure> Measured(const PixelView& window) { return MeasureImage(FindDrawing(window)); }

    bool Is(const std::optional<Measure>& measure, int width, int height, int size)
    {
        if (measure && measure->width == width && measure->height == height && measure->pixelSize == size)
            return true;
        if (measure)
            std::printf("Measured %dx%d x%d\n", measure->width, measure->height, measure->pixelSize);
        return false;
    }

    void TestImages()
    {
        const auto start = std::chrono::steady_clock::now();
        const auto game = Measured(Window(3440, 1440, 256, 256, 5).View());
        std::printf("One measure of 3440x1440, with the picture: %lld ms\n", static_cast<long long>(
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count()));
        EXPECT(Is(game, 1280, 1280, 5));
        EXPECT(game && game->left == 1080 && game->top == 80);
        EXPECT(Is(Measured(Window(3440, 1440, 512, 512, 2).View()), 1024, 1024, 2));
        EXPECT(Is(Measured(Window(3440, 1440, 768, 512, 2).View()), 1536, 1024, 2));
        EXPECT(Is(Measured(Window(1920, 1080, 256, 240, 4).View()), 1024, 960, 4));

        // Dark scenes, and an empty one.
        EXPECT(Is(Measured(Window(3440, 1440, 256, 256, 5, 0.01).View()), 1280, 1280, 5));
        EXPECT(Is(Measured(Window(3440, 1440, 256, 256, 5, 0).View()), 1280, 1280, 0));
        EXPECT(!Measured(Picture{ 640, 480, std::vector<uint32_t>(640 * 480, Opaque) }.View()));

        // Not centered, and too small.
        Picture moved = Window(3440, 1440, 256, 256, 5);
        for (int y = 600; y < 620; ++y)
            moved.pixels[static_cast<size_t>(y) * moved.width + 200] = 0xFFFFFFFF;
        EXPECT(!Measured(moved.View()));
        EXPECT(!Measured(Window(3440, 1440, 40, 40, 4).View()));

        // A small text that is not on the grid. Many of its columns change, but few pixels do.
        Picture text = Window(3440, 1440, 256, 256, 5, 0.5);
        std::mt19937 random(2);
        for (int y = 1300; y < 1312; ++y)
            for (int x = 1101; x < 1181; ++x)
                text.pixels[static_cast<size_t>(y) * text.width + x] = random() % 2 ? 0xFFFFFFFF : ImageBlack;
        EXPECT(Is(Measured(text.View()), 1280, 1280, 5));

        // Smoothed: colors change everywhere.
        Picture smooth = Window(3440, 1440, 1280, 1280, 1);
        EXPECT(Is(Measured(smooth.View()), 1280, 1280, 0));
    }

    void TestFilter()
    {
        const Measure game{ 1080, 80, 1280, 1280, 5 };
        const Measure plain{ 1080, 80, 1280, 1280, 0 };
        const Measure bands{ 1080, 180, 1280, 1080, 5 };
        const Measure desktop{ 952, 208, 1536, 1024, 2 };
        const Measure square{ 1208, 208, 1024, 1024, 2 };

        MeasureFilter filter(false);
        EXPECT(!filter.Add(std::nullopt) && !filter.Add(plain) && !filter.Add(plain) && !filter.Result());
        EXPECT(!filter.Add(game) && filter.Add(game) && filter.Result() == game);
        EXPECT(!filter.Add(game));

        // Black bands and a plain picture change nothing, a change must be seen twice.
        EXPECT(!filter.Add(bands) && !filter.Add(bands) && !filter.Add(plain) && !filter.Add(plain));
        EXPECT(!filter.Add(desktop) && !filter.Add(game) && filter.Result() == game);

        // Video modes, one after the other.
        EXPECT(!filter.Add(desktop) && filter.Add(desktop) && filter.Result() == desktop);
        for (int i = 0; i < 4; ++i)
            EXPECT(!filter.Add(square));
        EXPECT(filter.Add(square) && filter.Result() == square);
        EXPECT(!filter.Add(game) && filter.Add(game) && filter.Result() == game);

        // Black sky, seen in Parodius: only the stars are measured, and they are centered by chance.
        const Measure stars{ 1090, 80, 1260, 1280, 5 };
        const Measure fewStars{ 1240, 80, 960, 1280, 10 };
        for (int i = 0; i < 10; ++i)
            EXPECT(!filter.Add(stars));
        for (int i = 0; i < 10; ++i)
            EXPECT(!filter.Add(fewStars) && !filter.Add(fewStars) && !filter.Add(std::nullopt));
        EXPECT(filter.Result() == game);

        // A mode with other pixels does not need more time, even if it is smaller.
        EXPECT(!filter.Add(square) && filter.Add(square) && filter.Result() == square);

        // A plain picture gave a size that is too large.
        Measure large = game;
        large.pixelSize = 10;
        MeasureFilter other(false);
        EXPECT(!other.Add(large) && other.Add(large));
        EXPECT(!other.Add(game) && other.Add(game) && other.Result() == game);
        EXPECT(!other.Add(large) && !other.Add(large) && other.Result() == game);

        // Pixel size given by the host.
        MeasureFilter known(true);
        EXPECT(!known.Add(plain) && known.Add(plain));
    }

    // Modes of the X68000 in a window of 3440x1440.
    std::vector<Measure> X68000()
    {
        return PlaceModes({ { 256, 256 }, { 512, 512 }, { 768, 512 } }, 3440, 1440);
    }

    void TestModes()
    {
        const auto modes = X68000();
        const Measure game{ 1080, 80, 1280, 1280, 5 };
        const Measure square{ 1208, 208, 1024, 1024, 2 };
        const Measure desktop{ 952, 208, 1536, 1024, 2 };
        EXPECT(modes.size() == 3 && modes[0] == game && modes[1] == square && modes[2] == desktop);
        EXPECT(PlaceModes({ { 4000, 100 } }, 3440, 1440).empty());

        // Objects in a black picture: this part of the image, in emulated pixels.
        const auto draw = [](const Measure& mode, int left, int top, int width, int height)
        {
            Picture picture{ 3440, 1440, std::vector<uint32_t>(3440 * 1440, Opaque) };
            std::mt19937 random(3);
            for (int row = top; row < top + height; ++row)
                for (int column = left; column < left + width; ++column)
                {
                    const uint32_t color = random() | Opaque | 0x010101;
                    for (int y = 0; y < mode.pixelSize; ++y)
                        for (int x = 0; x < mode.pixelSize; ++x)
                            picture.pixels[static_cast<size_t>(mode.top + row * mode.pixelSize + y) * 3440 + mode.left + column * mode.pixelSize + x] = color;
                }
            return FindDrawing(picture.View());
        };
        const auto find = [&](const Drawing& drawing, const std::optional<Measure>& current) { return FindMode(drawing, modes, current, true); };

        // The pixels of a small object are enough to know the size of the image.
        EXPECT(find(draw(game, 100, 130, 16, 16), std::nullopt) == game);
        EXPECT(find(draw(square, 100, 130, 16, 16), std::nullopt) == square);
        EXPECT(find(draw(square, 100, 130, 16, 16), game) == square);
        EXPECT(find(draw(game, 100, 130, 16, 16), square) == game);

        // The same pixels in two modes: the place of the drawing decides.
        EXPECT(find(draw(desktop, 5, 10, 300, 20), std::nullopt) == desktop);
        EXPECT(find(draw(desktop, 5, 10, 300, 20), square) == desktop);
        EXPECT(find(draw(desktop, 300, 10, 16, 16), desktop) == desktop);
        EXPECT(find(draw(square, 0, 0, 512, 512), desktop) == square);

        // Nothing drawn, or another mode.
        EXPECT(!find(draw(game, 0, 0, 0, 0), game));
        const Measure other{ 760, 80, 1920, 1280, 5 };
        EXPECT(!find(draw(other, 0, 0, 384, 256), game));
        EXPECT(find(draw(other, 100, 100, 100, 100), other) == other);

        // A smoothed image: only its place counts.
        EXPECT(FindMode(draw({ 1080, 80, 1280, 1280, 1 }, 300, 300, 500, 500), modes, std::nullopt, false) == game);

        // A mode inside the current one takes more time.
        MeasureFilter filter(false);
        EXPECT(!filter.Add(desktop, true) && filter.Add(desktop, true));
        for (int i = 0; i < 2; ++i)
            EXPECT(!filter.Add(square, true));
        EXPECT(filter.Add(square, true) && !filter.Add(game, true) && filter.Add(game, true));
    }

    void TestShapes()
    {
        const Area wide = FitShape({ 0, 0, 3440, 1440 }, 4.0 / 3);
        EXPECT(wide.left == 760 && wide.top == 0 && wide.width == 1920 && wide.height == 1440);
        const Area tall = FitShape({ 0, 0, 1000, 1000 }, 4.0 / 3);
        EXPECT(tall.left == 0 && tall.top == 125 && tall.width == 1000 && tall.height == 750);

        const Area inside = AddMargin(wide, 30, 4.0 / 3);
        EXPECT(inside.left == 800 && inside.top == 30 && inside.width == 1840 && inside.height == 1380);
        const Area half = AddMargin(wide, 5000, 4.0 / 3);
        EXPECT(half.width == 960 && half.height == 720);

        Picture bezel{ 1920, 1080, std::vector<uint32_t>(1920 * 1080, Opaque) };
        EXPECT(!FitOpening(bezel.View(), 4.0 / 3));
        for (int y = 50; y < 950; ++y)
            for (int x = 300; x < 1700; ++x)
                bezel.pixels[y * 1920 + x] = 0;
        const auto fit = FitOpening(bezel.View(), 4.0 / 3);
        // The same bezel on a larger and wider screen, where the image must still be 4:3.
        const auto wider = FitStretchedOpening(bezel.View(), 3440, 1440, 4.0 / 3);
        EXPECT(wider && std::abs(wider->height - 1200) <= 2 && std::abs(wider->width - 1600) <= 2 && std::abs(wider->left + 800 - 1792) <= 2);
        EXPECT(fit && fit->left == 400 && fit->top == 50 && fit->width == 1200 && fit->height == 900);
    }
}

int wmain(int count, wchar_t** arguments)
{
    TestImages();
    TestFilter();
    TestShapes();
    TestModes();

    // For trials by hand: captures of a game window, or bezels for a 4:3 image.
    if (count > 1)
        UseComForever();
    for (int i = 1; i < count; ++i)
    {
        const Picture picture = LoadPicture(arguments[i]);
        std::printf("%ls\n", arguments[i]);
        if (const auto m = Measured(picture.View()))
            std::printf("  image %d,%d %dx%d, pixel x%d\n", m->left, m->top, m->width, m->height, m->pixelSize);
        const Drawing drawing = FindDrawing(picture.View());
        std::printf("  drawn %d,%d %dx%d\n", drawing.left, drawing.top, drawing.width, drawing.height);
        if (const auto m = FindMode(drawing, X68000(), std::nullopt, true); m && picture.width == 3440)
            std::printf("  X68000 mode %dx%d\n", m->width / m->pixelSize, m->height / m->pixelSize);
        if (const auto fit = FitOpening(picture.View(), 4.0 / 3))
            std::printf("  opening %d,%d %dx%d\n", fit->left, fit->top, fit->width, fit->height);
    }
    std::printf(g_failures == 0 ? "All passed\n" : "%d failures\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
