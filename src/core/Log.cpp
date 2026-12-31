#include "core/Log.h"

#include "Api.h"

#include <Windows.h>

#include <format>
#include <mutex>
#include <string>

namespace
{
    std::mutex g_mutex; // protects the two below
    HANDLE g_file = INVALID_HANDLE_VALUE;
    int g_level = SHADER_LOG_INFO;

    const wchar_t* LevelName(int level)
    {
        switch (level)
        {
        case SHADER_LOG_ERROR: return L"error";
        case SHADER_LOG_WARNING: return L"warning";
        case SHADER_LOG_INFO: return L"info";
        default: return L"debug";
        }
    }
}

namespace shaderlayer::log
{
    bool Open(const wchar_t* path, int level) noexcept
    {
        try
        {
            const std::lock_guard lock(g_mutex);
            if (g_file != INVALID_HANDLE_VALUE)
                CloseHandle(g_file);
            g_file = INVALID_HANDLE_VALUE;
            g_level = level;
            if (path == nullptr)
                return true;

            // Append mode and full sharing: two processes can use the same file.
            g_file = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            return g_file != INVALID_HANDLE_VALUE;
        }
        catch (...)
        {
            return false;
        }
    }

    void Write(int level, std::wstring_view message) noexcept
    {
        try
        {
            const std::lock_guard lock(g_mutex);
            if (g_file == INVALID_HANDLE_VALUE || level > g_level)
                return;

            SYSTEMTIME t{};
            GetLocalTime(&t);
            std::wstring line = std::format(L"{:04}-{:02}-{:02} {:02}:{:02}:{:02}.{:03} {} {}",
                t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, LevelName(level), message);

            // One event per line, even if a compiler message has several.
            for (wchar_t& c : line)
            {
                if (c == L'\r' || c == L'\n')
                    c = L' ';
            }
            line += L"\r\n";

            const int length = static_cast<int>(line.size());
            const int size = WideCharToMultiByte(CP_UTF8, 0, line.data(), length, nullptr, 0, nullptr, nullptr);
            std::string bytes(static_cast<size_t>(size), '\0');
            WideCharToMultiByte(CP_UTF8, 0, line.data(), length, bytes.data(), size, nullptr, nullptr);
            DWORD written = 0;
            WriteFile(g_file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr);
        }
        catch (...)
        {
        }
    }
}
