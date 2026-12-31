// Tests of the settings file, without the DLL.

#include "core/Settings.h"

#include <cstdio>
#include <fstream>
#include <iterator>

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

    Settings Parse(std::string_view text) { return ParseSettings(text, L"C:\\base"); }

    bool IsDefault(const Settings& s)
    {
        return !s.aspect && s.pixelSize == 0 && s.margin == 0 && s.interval == 0 && s.cache && s.cacheFolder.empty() && !s.logLevel;
    }

    // One wrong line gives the default value and one warning.
    bool IsRefused(std::string_view text)
    {
        const Settings s = Parse(text);
        return IsDefault(s) && s.warnings.size() == 1;
    }
}

int main()
{
    EXPECT(IsDefault(Parse("")) && Parse("").warnings.empty());

    const Settings all = Parse("\xEF\xBB\xBF; comment\r\n[image]\r\n aspect = 16 : 9 \r\nPixelSize=5\r\nMARGIN=\"12\"\r\n"
        "[Measure]\r\nInterval=500\r\n[Cache]\r\nEnabled=0\r\nFolder=..\\d\xC3\xA9j\xC3\xA0\r\n[Log]\r\nLevel=0");
    EXPECT(all.warnings.empty());
    EXPECT(all.aspect && all.aspect->width == 16 && all.aspect->height == 9);
    EXPECT(all.pixelSize == 5 && all.margin == 12 && all.interval == 500);
    EXPECT(!all.cache && all.cacheFolder == L"C:\\d\u00E9j\u00E0" && all.logLevel == 0);
    EXPECT(Parse("[Cache]\nFolder=D:\\cache").cacheFolder == L"D:\\cache");
    EXPECT(Parse("[Measure]\nInterval=0").warnings.empty());
    const Settings empty = Parse("[Image]\nAspect=\nPixelSize=\n[Cache]\nEnabled=\nFolder=\n[Log]\nLevel=");
    EXPECT(IsDefault(empty) && empty.warnings.empty());

    for (const char* text : { "[Image]\nAspect=4", "[Image]\nAspect=4:0", "[Image]\nAspect=:3", "[Image]\nAspect=4:3:2", "[Image]\nAspect=100:3",
        "[Image]\nPixelSize=65", "[Image]\nPixelSize=2.5", "[Image]\nMargin=-1", "[Image]\nMargin=501", "[Image]\nMargin=99999999999",
        "[Measure]\nInterval=49", "[Measure]\nInterval=5001", "[Cache]\nEnabled=2", "[Cache]\nEnabled=yes", "[Log]\nLevel=4",
        "[Image]\nOther=1", "Margin=1", "[Image]\nMargin", "[Cache]\nFolder=\xE9" })
    {
        if (!IsRefused(text))
            std::printf("%s\n", text);
        EXPECT(IsRefused(text));
    }
    // The other lines are still used.
    const Settings mixed = Parse("[Image]\nAspect=wrong\nMargin=7\n");
    EXPECT(mixed.margin == 7 && mixed.warnings.size() == 1 && mixed.warnings.front().find(L"line 2 ") != std::wstring::npos);

    // The example changes nothing.
    std::ifstream file(EXAMPLE_FILE, std::ios::binary);
    const std::string example{ std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
    EXPECT(example.size() > 100);
    EXPECT(IsDefault(Parse(example)) && Parse(example).warnings.empty());

    std::printf(g_failures == 0 ? "All passed\n" : "%d failures\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
