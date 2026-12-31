#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace shaderlayer
{
    // The optional settings file of the user. They replace the choices of the host.
    struct Settings
    {
        struct Shape
        {
            int width;
            int height;
        };

        std::optional<Shape> aspect;
        int pixelSize = 0;       // 0: chosen by the host
        int margin = 0;          // screen pixels
        int interval = 0;        // ms between two measures, 0: automatic
        bool cache = true;       // false: never keep the compiled shaders
        std::wstring cacheFolder; // whole path, empty: chosen by the host
        std::optional<int> logLevel;

        // What to write in the log once it is open.
        std::wstring file; // empty: there is none
        std::vector<std::wstring> warnings;
    };

    // Reads PRODUCT_NAME.ini in the folder of this module. Never throws.
    Settings ReadSettings() noexcept;

    // text is UTF-8. Relative paths start from folder. Wrong values are ignored, with one warning each.
    Settings ParseSettings(std::string_view text, const std::filesystem::path& folder);
}
