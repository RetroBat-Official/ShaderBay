#pragma once

#include "core/Result.h"
#include "engine/compiler/ShaderGC.h"

#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>

namespace shaderlayer
{
    // Compiles the presets on one thread, that lasts as long as the process: the GLSL compiler
    // keeps data for each thread that uses it. Never destroy this object.
    class PresetCompiler
    {
    public:
        PresetCompiler();

        // Folder where the compiled shaders are kept. Empty: they are not.
        void SetCacheFolder(std::filesystem::path folder);

        // Compiles a preset in advance, for the next call to Compile with the same path.
        void Prepare(const std::filesystem::path& path);

        // Waits for the end of the compilation.
        Result Compile(const std::filesystem::path& path, std::unique_ptr<PresetDef>& preset);

    private:
        struct Preset
        {
            std::filesystem::path path;
            Result result;
            std::unique_ptr<PresetDef> preset;
        };

        void Run();
        void Add(std::function<void()> work);

        // Only used by the thread.
        ShaderCache m_cache;
        std::optional<Preset> m_prepared;

        std::mutex m_mutex; // protects m_work
        std::condition_variable m_added;
        std::deque<std::function<void()>> m_work;
    };
}
