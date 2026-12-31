#include "core/Settings.h"

#include "Product.h"

#include <Windows.h>

#include <algorithm>
#include <format>
#include <fstream>
#include <iterator>

namespace
{
    namespace fs = std::filesystem;
    using shaderlayer::Settings;

    constexpr uintmax_t MaxFileSize = 1024 * 1024;

    std::optional<std::wstring> FromUtf8(std::string_view text)
    {
        if (text.empty())
            return std::wstring();
        const int length = static_cast<int>(text.size());
        const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), length, nullptr, 0);
        if (size == 0)
            return std::nullopt;
        std::wstring result(static_cast<size_t>(size), L'\0');
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), length, result.data(), size);
        return result;
    }

    std::wstring_view Trim(std::wstring_view text)
    {
        constexpr std::wstring_view blanks = L" \t\r";
        const size_t first = text.find_first_not_of(blanks);
        if (first == std::wstring_view::npos)
            return {};
        return text.substr(first, text.find_last_not_of(blanks) - first + 1);
    }

    bool SameName(std::wstring_view a, std::wstring_view b)
    {
        return CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
    }

    // Whole numbers only, without a sign.
    std::optional<int> ToNumber(std::wstring_view text, int min, int max)
    {
        const bool digits = std::ranges::all_of(text, [](wchar_t c) { return c >= L'0' && c <= L'9'; });
        if (text.empty() || text.size() > 6 || !digits)
            return std::nullopt;
        int number = 0;
        for (const wchar_t c : text)
            number = number * 10 + (c - L'0');
        return number >= min && number <= max ? std::optional(number) : std::nullopt;
    }

    // Applies one setting. Returns an empty text, or what is wrong.
    std::wstring Apply(Settings& settings, std::wstring_view section, std::wstring_view key, std::wstring_view value, const fs::path& folder)
    {
        const auto is = [&](std::wstring_view s, std::wstring_view k) { return SameName(section, s) && SameName(key, k); };

        // An empty value is the default one. The last line wins, even if it is wrong.
        const auto setNumber = [&](auto& setting, int min, int max, bool zero, std::wstring_view expected) -> std::wstring
        {
            setting = {};
            if (value.empty())
                return {};
            auto number = ToNumber(value, min, max);
            if (!number && zero)
                number = ToNumber(value, 0, 0);
            if (!number)
                return std::format(L"{} must be {}, not {}", key, expected, value);
            setting = *number;
            return {};
        };

        if (is(L"Image", L"Aspect"))
        {
            settings.aspect.reset();
            if (value.empty())
                return {};
            const size_t colon = value.find(L':');
            const auto width = ToNumber(Trim(value.substr(0, colon)), 1, 10000);
            const auto height = colon == std::wstring_view::npos ? std::nullopt : ToNumber(Trim(value.substr(colon + 1)), 1, 10000);
            if (!width || !height || *width > *height * 10 || *height > *width * 10)
                return std::format(L"{} must be two whole numbers, for example 4:3, not {}", key, value);
            settings.aspect = { *width, *height };
        }
        else if (is(L"Image", L"PixelSize"))
            return setNumber(settings.pixelSize, 0, 64, false, L"a whole number from 0 to 64");
        else if (is(L"Image", L"Margin"))
            return setNumber(settings.margin, 0, 500, false, L"a whole number from 0 to 500");
        else if (is(L"Measure", L"Interval"))
            return setNumber(settings.interval, 50, 5000, true, L"0, or a whole number from 50 to 5000");
        else if (is(L"Cache", L"Enabled"))
        {
            std::optional<int> enabled;
            std::wstring problem = setNumber(enabled, 0, 1, false, L"0 or 1");
            settings.cache = enabled != 0;
            return problem;
        }
        else if (is(L"Cache", L"Folder"))
        {
            settings.cacheFolder.clear();
            if (!value.empty())
                settings.cacheFolder = (folder / value).lexically_normal().native();
        }
        else if (is(L"Log", L"Level"))
            return setNumber(settings.logLevel, 0, 3, false, L"a whole number from 0 to 3");
        else
            return std::format(L"unknown setting: [{}] {}", section, key);
        return {};
    }

    fs::path ModuleFolder()
    {
        HMODULE module = nullptr;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                reinterpret_cast<LPCWSTR>(&ModuleFolder), &module))
            return {};
        std::wstring path(32768, L'\0');
        path.resize(GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size())));
        return fs::path(path).parent_path();
    }
}

namespace shaderlayer
{
    Settings ParseSettings(std::string_view text, const fs::path& folder)
    {
        Settings settings;
        std::wstring section;
        if (text.starts_with("\xEF\xBB\xBF"))
            text.remove_prefix(3);

        for (int number = 1; !text.empty(); ++number)
        {
            const size_t end = text.find('\n');
            const std::optional<std::wstring> wide = FromUtf8(text.substr(0, end));
            text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);

            std::wstring problem;
            if (!wide)
                problem = L"the text is not in UTF-8";
            else if (const std::wstring_view line = Trim(*wide); line.empty() || line.front() == L';' || line.front() == L'#')
                continue;
            else if (line.front() == L'[' && line.back() == L']')
                section = Trim(line.substr(1, line.size() - 2));
            else if (const size_t equals = line.find(L'='); equals == std::wstring_view::npos)
                problem = std::format(L"not a setting: {}", line);
            else
            {
                std::wstring_view value = Trim(line.substr(equals + 1));
                if (value.size() >= 2 && value.front() == L'"' && value.back() == L'"')
                    value = value.substr(1, value.size() - 2);
                problem = Apply(settings, section, Trim(line.substr(0, equals)), value, folder);
            }
            if (!problem.empty())
                settings.warnings.push_back(std::format(L"Settings, line {} is ignored: {}", number, problem));
        }
        return settings;
    }

    Settings ReadSettings() noexcept
    {
        try
        {
            const fs::path folder = ModuleFolder();
            const fs::path path = folder / (L"" PRODUCT_NAME L".ini");
            std::error_code error;
            if (folder.empty() || !fs::is_regular_file(path, error))
                return {};

            std::ifstream file(path, std::ios::binary);
            const uintmax_t size = fs::file_size(path, error);
            std::string text;
            Settings settings;
            if (file && !error && size <= MaxFileSize)
            {
                text.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
                settings = ParseSettings(text, folder);
            }
            else
                settings.warnings.push_back(L"The settings file cannot be read.");
            settings.file = path.native();
            return settings;
        }
        catch (...)
        {
            return {};
        }
    }
}
