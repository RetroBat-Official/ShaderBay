#include "Api.h"

#include "Product.h"
#include "capture/WindowCapture.h"
#include "core/Com.h"
#include "core/Log.h"
#include "core/Result.h"
#include "core/Settings.h"
#include "layout/Bezel.h"
#include "output/PresetCompiler.h"
#include "output/Session.h"

#include <Windows.h>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <format>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace
{
    using namespace shaderlayer;

    struct State
    {
        State()
        {
            UseCache({});
        }

        // The settings file decides first.
        void UseCache(std::filesystem::path folder)
        {
            if (!settings.cacheFolder.empty())
                folder = settings.cacheFolder;
            compiler.SetCacheFolder(settings.cache ? std::move(folder) : std::filesystem::path());
        }

        const Settings settings = ReadSettings(); // once for the whole process
        std::mutex loading; // held during Shader_LoadPreset, always taken before the other one
        PresetCompiler compiler;

        std::mutex mutex; // protects every member below, never held during a compilation
        std::shared_ptr<Session> session;
        LayoutChoice layout;
        std::wstring lastError;
    };

    // Never destroyed: threads can still use it while the process ends.
    State& GetState()
    {
        static State& state = *new State;
        return state;
    }

    // Common frame of the functions: error message, log, and no exception to the caller.
    template <typename Work>
    int Run(const wchar_t* name, Work work) noexcept
    {
        try
        {
            Result result;
            try
            {
                result = work(GetState());
            }
            catch (...)
            {
                result = ResultOfException(SHADER_INTERNAL);
            }

            if (!result.Ok())
                log::Write(SHADER_LOG_ERROR, std::format(L"{}: code {}: {}", name, result.code, result.message));
            State& state = GetState();
            const std::lock_guard lock(state.mutex);
            state.lastError = std::move(result.message);
            return result.code;
        }
        catch (...)
        {
            return SHADER_INTERNAL;
        }
    }

    int CopyText(std::wstring_view text, wchar_t* buffer, int bufferChars)
    {
        if (buffer == nullptr || bufferChars <= 0)
            return SHADER_BAD_ARGUMENT;
        buffer[0] = L'\0';
        if (text.size() >= static_cast<size_t>(bufferChars))
            return SHADER_BAD_ARGUMENT;
        text.copy(buffer, text.size());
        buffer[text.size()] = L'\0';
        return SHADER_OK;
    }

    // Largest side of a Direct3D 11 texture.
    constexpr int MaxSize = 16384;

    constexpr int MaxModes = 64;

    // Largest size of an emulated pixel that the host can give.
    constexpr float MaxPixelSize = 64;

    bool IsValid(const ShaderLayout& layout)
    {
        const auto position = [](int value) { return value >= -MaxSize && value <= MaxSize; };
        const auto size = [](int value) { return value > 0 && value <= MaxSize; };
        return position(layout.cropLeft) && position(layout.cropTop) && size(layout.cropWidth) && size(layout.cropHeight)
            && position(layout.destLeft) && position(layout.destTop) && size(layout.destWidth) && size(layout.destHeight)
            && std::isfinite(layout.pixelSize) && layout.pixelSize >= 1
            && layout.pixelSize <= layout.cropWidth && layout.pixelSize <= layout.cropHeight;
    }

    // Gives the full path of a preset that exists.
    Result FindPreset(const wchar_t* path, std::filesystem::path& file)
    {
        if (path == nullptr || *path == L'\0')
            return Fail(SHADER_BAD_ARGUMENT, L"The path of the preset is empty.");
        file = path;
        const std::wstring extension = file.extension().native();
        if (_wcsicmp(extension.c_str(), L".slangp") != 0 && _wcsicmp(extension.c_str(), L".slang") != 0)
            return Fail(SHADER_BAD_ARGUMENT, L"The preset is not a .slangp or .slang file.");
        std::error_code error;
        if (!std::filesystem::is_regular_file(file, error))
            return Fail(SHADER_PRESET_NOT_FOUND, L"File not found: " + file.native());
        file = std::filesystem::absolute(file);
        return {};
    }

    void UseLayout(State& state, LayoutChoice layout)
    {
        const std::lock_guard lock(state.mutex);
        state.layout = std::move(layout);
        if (state.session)
            state.session->SetLayout(state.layout);
    }

    std::shared_ptr<Session> CurrentSession(State& state)
    {
        const std::lock_guard lock(state.mutex);
        return state.session;
    }
}

int __cdecl Shader_SetLog(const wchar_t* path, int level)
{
    try
    {
        const Settings& settings = GetState().settings;
        if (level < SHADER_LOG_ERROR || level > SHADER_LOG_DEBUG || !log::Open(path, settings.logLevel.value_or(level)))
            return SHADER_BAD_ARGUMENT;
        log::Write(SHADER_LOG_INFO, L"" PRODUCT_NAME L" " PRODUCT_VERSION);
        if (!settings.file.empty())
            log::Write(SHADER_LOG_INFO, L"Settings file: " + settings.file);
        for (const std::wstring& warning : settings.warnings)
            log::Write(SHADER_LOG_WARNING, warning);
        return SHADER_OK;
    }
    catch (...)
    {
        return SHADER_INTERNAL;
    }
}

int __cdecl Shader_Start(void* gameWindow)
{
    return Run(L"Start", [&](State& state) -> Result
    {
        const HWND game = static_cast<HWND>(gameWindow);
        if (!IsWindow(game))
            return Fail(SHADER_WINDOW_NOT_FOUND, L"The window of the game does not exist.");
        if (!WindowCapture::IsSupported())
            return Fail(SHADER_UNSUPPORTED_WINDOWS, L"This version of Windows cannot capture a window.");

        std::shared_ptr<Session> old; // destroyed after the lock
        const std::lock_guard lock(state.mutex);
        float fps = 0;
        if (state.session && state.session->Status(fps).Ok())
            return Fail(SHADER_ALREADY_RUNNING, L"A session is already running.");
        old = std::move(state.session);

        auto session = std::make_shared<Session>(game);
        session->SetLayout(state.layout);
        Result result = session->Start();
        if (result.Ok())
            state.session = std::move(session);
        return result;
    });
}

int __cdecl Shader_SetCacheFolder(const wchar_t* path)
{
    return Run(L"SetCacheFolder", [&](State& state) -> Result
    {
        state.UseCache(path != nullptr ? path : L"");
        return {};
    });
}

int __cdecl Shader_PreparePreset(const wchar_t* path)
{
    return Run(L"PreparePreset", [&](State& state) -> Result
    {
        std::filesystem::path file;
        Result result = FindPreset(path, file);
        if (result.Ok())
            state.compiler.Prepare(file);
        return result;
    });
}

int __cdecl Shader_LoadPreset(const wchar_t* path)
{
    return Run(L"LoadPreset", [&](State& state) -> Result
    {
        std::filesystem::path file;
        if (Result result = FindPreset(path, file); !result.Ok())
            return result;

        const std::lock_guard loading(state.loading);
        const auto session = CurrentSession(state);
        if (!session)
            return Fail(SHADER_NOT_RUNNING, L"No session is running.");

        std::unique_ptr<PresetDef> preset;
        Result result = state.compiler.Compile(file, preset);
        return result.Ok() ? session->Show(std::move(preset)) : result;
    });
}

int __cdecl Shader_SetLayout(const ShaderLayout* layout)
{
    return Run(L"SetLayout", [&](State& state) -> Result
    {
        if (layout != nullptr && !IsValid(*layout))
            return Fail(SHADER_BAD_ARGUMENT, L"The layout has an empty or oversized area, or a wrong pixel size.");
        UseLayout(state, { nullptr, layout != nullptr ? std::optional(*layout) : std::nullopt });
        return {};
    });
}

int __cdecl Shader_SetAutoLayout(const ShaderAutoLayout* layout)
{
    return Run(L"SetAutoLayout", [&](State& state) -> Result
    {
        const auto isSide = [](int value) { return value > 0 && value <= MaxSize; };
        if (layout == nullptr || !isSide(layout->aspectWidth) || !isSide(layout->aspectHeight)
            || !std::isfinite(layout->pixelSize) || (layout->pixelSize != 0 && (layout->pixelSize < 1 || layout->pixelSize > MaxPixelSize)))
            return Fail(SHADER_BAD_ARGUMENT, L"The proportions or the pixel size are wrong.");

        if (layout->modeCount < 0 || layout->modeCount > MaxModes || (layout->modeCount > 0 && layout->modes == nullptr))
            return Fail(SHADER_BAD_ARGUMENT, L"The list of video modes is wrong.");

        auto options = std::make_shared<AutoLayoutOptions>();
        for (int i = 0; i < layout->modeCount; ++i)
        {
            if (!isSide(layout->modes[i].width) || !isSide(layout->modes[i].height))
                return Fail(SHADER_BAD_ARGUMENT, L"A video mode has a wrong size.");
            options->modes.push_back(layout->modes[i]);
        }
        options->aspect = static_cast<double>(layout->aspectWidth) / layout->aspectHeight;
        options->pixelSize = layout->pixelSize;

        const Settings& settings = state.settings;
        if (settings.aspect)
            options->aspect = static_cast<double>(settings.aspect->width) / settings.aspect->height;
        if (settings.pixelSize > 0)
            options->pixelSize = static_cast<float>(settings.pixelSize);
        options->margin = settings.margin;
        options->interval = std::chrono::milliseconds(settings.interval);

        if (layout->bezelPath != nullptr && *layout->bezelPath != L'\0')
        {
            try
            {
                UseComForever();
                options->bezel = LoadPicture(layout->bezelPath);
            }
            catch (...)
            {
                return Fail(SHADER_BAD_ARGUMENT, std::format(L"The bezel cannot be read: {}: {}", layout->bezelPath,
                    ResultOfException(SHADER_BAD_ARGUMENT).message));
            }
            if (!FitOpening(options->bezel->View(), options->aspect))
                return Fail(SHADER_BAD_ARGUMENT, std::format(L"The bezel has no usable opening in its middle: {}", layout->bezelPath));
        }
        UseLayout(state, { std::move(options), std::nullopt });
        return {};
    });
}

int __cdecl Shader_GetLayout(ShaderLayout* layout)
{
    if (layout == nullptr)
        return SHADER_BAD_ARGUMENT;
    *layout = {};
    const auto session = CurrentSession(GetState());
    if (!session)
        return SHADER_NOT_RUNNING;
    const auto used = session->UsedLayout();
    if (!used)
        return SHADER_NOT_DISPLAYED;
    *layout = *used;
    return SHADER_OK;
}

int __cdecl Shader_GetStatus(float* fps)
{
    if (fps != nullptr)
        *fps = 0;
    try
    {
        State& state = GetState();
        const std::lock_guard lock(state.mutex);
        float value = 0;
        Result result = state.session ? state.session->Status(value) : Fail(SHADER_NOT_RUNNING, L"No session is running.");
        if (fps != nullptr)
            *fps = value;
        state.lastError = std::move(result.message); // not logged: this function is called often
        return result.code;
    }
    catch (...)
    {
        return SHADER_INTERNAL;
    }
}

int __cdecl Shader_Stop(void)
{
    return Run(L"Stop", [](State& state) -> Result
    {
        std::shared_ptr<Session> session;
        {
            const std::lock_guard lock(state.mutex);
            session = std::move(state.session);
        }
        if (session)
            session->Stop(); // here, even if Shader_LoadPreset still refers to it
        return {};
    });
}

int __cdecl Shader_GetLastError(wchar_t* buffer, int bufferChars)
{
    if (buffer == nullptr || bufferChars <= 0)
        return SHADER_BAD_ARGUMENT;
    try
    {
        State& state = GetState();
        const std::lock_guard lock(state.mutex);
        return CopyText(std::wstring_view(state.lastError).substr(0, static_cast<size_t>(bufferChars) - 1), buffer, bufferChars);
    }
    catch (...)
    {
        return SHADER_INTERNAL;
    }
}

int __cdecl Shader_GetVersion(wchar_t* buffer, int bufferChars)
{
    return CopyText(L"" PRODUCT_VERSION, buffer, bufferChars);
}
