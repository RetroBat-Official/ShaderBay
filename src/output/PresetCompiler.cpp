#include "output/PresetCompiler.h"

#include "core/Log.h"

#include <chrono>
#include <format>
#include <future>
#include <sstream>
#include <thread>
#include <utility>

namespace
{
    using namespace shaderlayer;

    Result CompileNow(const std::filesystem::path& path, const ShaderCache& cache, std::unique_ptr<PresetDef>& preset) noexcept
    {
        try
        {
            const auto start = std::chrono::steady_clock::now();
            std::ostringstream messages;
            bool warning = false;
            preset.reset(ShaderGC::CompilePreset(path, messages, warning, cache));
            preset->MakeDynamic(); // the preset owns its data

            const std::chrono::duration<double> time = std::chrono::steady_clock::now() - start;
            log::Write(SHADER_LOG_INFO, std::format(L"Compiled in {:.2f} s, {} passes: {}",
                time.count(), preset->ShaderDefs.size(), path.native()));
            const std::string text = messages.str();
            if (!text.empty())
                log::Write(SHADER_LOG_DEBUG, std::wstring(text.begin(), text.end()));
            return {};
        }
        catch (...)
        {
            return ResultOfException(SHADER_PRESET_FAILED);
        }
    }
}

namespace shaderlayer
{
    PresetCompiler::PresetCompiler()
    {
        std::thread(&PresetCompiler::Run, this).detach();
    }

    Result PresetCompiler::Compile(const std::filesystem::path& path, std::unique_ptr<PresetDef>& preset)
    {
        std::promise<Result> done;
        Add([&]
        {
            auto prepared = std::exchange(m_prepared, std::nullopt);
            Result result;
            if (prepared && prepared->path == path)
            {
                preset = std::move(prepared->preset);
                result = std::move(prepared->result);
            }
            else
                result = CompileNow(path, m_cache, preset);
            done.set_value(std::move(result));
        });
        return done.get_future().get();
    }

    void PresetCompiler::Prepare(const std::filesystem::path& path)
    {
        Add([this, path]
        {
            m_prepared.reset();
            Preset prepared{ path, {}, nullptr };
            prepared.result = CompileNow(path, m_cache, prepared.preset);
            m_prepared = std::move(prepared);
        });
    }

    void PresetCompiler::SetCacheFolder(std::filesystem::path folder)
    {
        Add([this, folder = std::move(folder)] { m_cache = folder.empty() ? ShaderCache() : ShaderCache(folder); });
    }

    void PresetCompiler::Add(std::function<void()> work)
    {
        {
            const std::lock_guard lock(m_mutex);
            m_work.push_back(std::move(work));
        }
        m_added.notify_one();
    }

    void PresetCompiler::Run()
    {
        for (;;)
        {
            std::function<void()> work;
            {
                std::unique_lock lock(m_mutex);
                m_added.wait(lock, [this] { return !m_work.empty(); });
                work = std::move(m_work.front());
                m_work.pop_front();
            }
            work();
        }
    }
}
