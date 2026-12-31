// Command line over the DLL, to use it without a host program. It finds the windows, waits and prints.

#include "Api.h"

#include "Product.h"

#include <Windows.h>
#include <TlHelp32.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <format>
#include <string>
#include <string_view>
#include <vector>

namespace
{
    struct Options
    {
        std::wstring process;
        std::wstring preset;
        std::wstring log;
        std::wstring cache;
        ShaderLayout layout{};
        ShaderAutoLayout automatic{};
        std::wstring bezel;
        std::vector<ShaderMode> modes;
        bool hasCrop = false;
        bool hasDest = false;
        float pixelSize = 0;
        double seconds = 0;
        HWND window = nullptr;
    };

    volatile bool g_stop = false;

    BOOL WINAPI OnConsole(DWORD)
    {
        g_stop = true;
        Sleep(3000); // the process ends when this function returns, let main stop the session
        return TRUE;
    }

    void Print(const std::wstring& text)
    {
        const std::wstring line = text + L"\n";
        const int size = WideCharToMultiByte(CP_UTF8, 0, line.data(), static_cast<int>(line.size()), nullptr, 0, nullptr, nullptr);
        std::string bytes(static_cast<size_t>(size), '\0');
        WideCharToMultiByte(CP_UTF8, 0, line.data(), static_cast<int>(line.size()), bytes.data(), size, nullptr, nullptr);
        std::fwrite(bytes.data(), 1, bytes.size(), stdout);
        std::fflush(stdout);
    }

    int Report(int code)
    {
        if (code != SHADER_OK)
        {
            wchar_t message[4096]{};
            Shader_GetLastError(message, 4096);
            Print(std::format(L"Error {}: {}", code, message));
        }
        return code;
    }

    std::vector<DWORD> FindProcesses(std::wstring name)
    {
        if (!name.ends_with(L".exe"))
            name += L".exe";
        std::vector<DWORD> found;
        const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        PROCESSENTRY32W entry{ sizeof(entry) };
        for (BOOL ok = Process32FirstW(snapshot, &entry); ok; ok = Process32NextW(snapshot, &entry))
        {
            if (_wcsicmp(entry.szExeFile, name.c_str()) == 0)
                found.push_back(entry.th32ProcessID);
        }
        CloseHandle(snapshot);
        return found;
    }

    // Largest visible window of a program.
    HWND FindProgramWindow(const std::wstring& name)
    {
        struct Search
        {
            std::vector<DWORD> processes;
            HWND best = nullptr;
            LONGLONG area = 0;
        } search{ FindProcesses(name) };

        EnumWindows([](HWND window, LPARAM parameter) -> BOOL
        {
            Search& s = *reinterpret_cast<Search*>(parameter);
            DWORD process = 0;
            GetWindowThreadProcessId(window, &process);
            RECT client{};
            if (!IsWindowVisible(window) || !GetClientRect(window, &client))
                return TRUE;
            for (const DWORD id : s.processes)
            {
                const LONGLONG area = static_cast<LONGLONG>(client.right) * client.bottom;
                if (id == process && area > s.area)
                {
                    s.best = window;
                    s.area = area;
                }
            }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&search));
        return search.best;
    }

    int Usage()
    {
        Print(L"Usage: " PRODUCT_NAME L" --process <name> --preset <file.slangp> [options]\n"
            L"\n"
            L"Draws the window of a program with a RetroArch shader, until it closes or Ctrl+C.\n"
            L"\n"
            L"  --process <name>           program to draw, for example XM6\n"
            L"  --window <handle>          or its window, in hexadecimal\n"
            L"  --preset <path>            .slangp or .slang file\n"
            L"  --aspect <w:h>             find the image in the window, and give it this shape, for example 4:3\n"
            L"  --bezel <path>             with --aspect: picture whose opening must hold the image\n"
            L"  --modes <wxh,wxh...>       with --aspect: video modes of the machine, for example 256x256,512x512\n"
            L"  --crop <l,t,w,h>           without --aspect: emulated image in the window, in pixels\n"
            L"  --pixel-size <n>           screen pixels per emulated pixel. Measured with --aspect, otherwise 1\n"
            L"  --dest <l,t,w,h>           where to draw the image in the window\n"
            L"  --seconds <n>              stop after this time\n"
            L"  --cache <folder>           keep the compiled shaders in this folder\n"
            L"  --log <path>               log file\n"
            L"\n"
            L"--crop and --dest go together. The preset takes a few seconds to compile.");
        return SHADER_BAD_ARGUMENT;
    }

    bool ReadArea(const std::wstring& text, int& left, int& top, int& width, int& height)
    {
        wchar_t rest = 0;
        return swscanf_s(text.c_str(), L"%d,%d,%d,%d%c", &left, &top, &width, &height, &rest, 1) == 4;
    }

    bool ReadShape(const std::wstring& text, int& width, int& height)
    {
        wchar_t rest = 0;
        return swscanf_s(text.c_str(), L"%d:%d%c", &width, &height, &rest, 1) == 2 && width > 0 && height > 0;
    }

    bool ReadModes(const std::wstring& text, std::vector<ShaderMode>& modes)
    {
        for (size_t start = 0; start <= text.size();)
        {
            const size_t end = std::min(text.find(L',', start), text.size());
            ShaderMode mode{};
            wchar_t rest = 0;
            if (swscanf_s(text.substr(start, end - start).c_str(), L"%dx%d%c", &mode.width, &mode.height, &rest, 1) != 2)
                return false;
            modes.push_back(mode);
            start = end + 1;
        }
        return true;
    }

    bool Parse(int count, wchar_t** arguments, Options& options)
    {
        for (int i = 1; i < count; i += 2)
        {
            const std::wstring_view name = arguments[i];
            if (i + 1 >= count)
                return false;
            const std::wstring value = arguments[i + 1];
            ShaderLayout& layout = options.layout;

            if (name == L"--process")
                options.process = value;
            else if (name == L"--window")
                options.window = reinterpret_cast<HWND>(_wcstoui64(value.c_str(), nullptr, 16));
            else if (name == L"--preset")
                options.preset = value;
            else if (name == L"--cache")
                options.cache = value;
            else if (name == L"--log")
                options.log = value;
            else if (name == L"--seconds")
                options.seconds = _wtof(value.c_str());
            else if (name == L"--pixel-size")
                options.pixelSize = static_cast<float>(_wtof(value.c_str()));
            else if (name == L"--bezel")
                options.bezel = value;
            else if (name == L"--modes" && ReadModes(value, options.modes))
                continue;
            else if (name == L"--aspect" && ReadShape(value, options.automatic.aspectWidth, options.automatic.aspectHeight))
                continue;
            else if (name == L"--crop" && ReadArea(value, layout.cropLeft, layout.cropTop, layout.cropWidth, layout.cropHeight))
                options.hasCrop = true;
            else if (name == L"--dest" && ReadArea(value, layout.destLeft, layout.destTop, layout.destWidth, layout.destHeight))
                options.hasDest = true;
            else
                return false;
        }
        options.layout.pixelSize = options.pixelSize > 0 ? options.pixelSize : 1;
        options.automatic.pixelSize = options.pixelSize;
        const bool automatic = options.automatic.aspectWidth > 0;
        if (automatic ? options.hasCrop : !options.bezel.empty() || !options.modes.empty())
            return false;
        return !options.preset.empty() && options.hasCrop == options.hasDest && (options.window != nullptr) != !options.process.empty();
    }
}

int wmain(int count, wchar_t** arguments)
{
    Options options;
    if (!Parse(count, arguments, options))
        return Usage();
    SetConsoleCtrlHandler(OnConsole, TRUE);

    if (!options.log.empty() && Shader_SetLog(options.log.c_str(), SHADER_LOG_DEBUG) != SHADER_OK)
        Print(L"The log file cannot be opened.");
    if (!options.cache.empty())
        Shader_SetCacheFolder(options.cache.c_str());
    if (options.hasCrop)
    {
        if (const int code = Report(Shader_SetLayout(&options.layout)))
            return code;
    }

    if (options.automatic.aspectWidth > 0)
    {
        options.automatic.bezelPath = options.bezel.empty() ? nullptr : options.bezel.c_str();
        options.automatic.modes = options.modes.data();
        options.automatic.modeCount = static_cast<int>(options.modes.size());
        if (const int code = Report(Shader_SetAutoLayout(&options.automatic)))
            return code;
    }

    const HWND window = options.window != nullptr ? options.window : FindProgramWindow(options.process);
    if (const int code = Report(Shader_Start(window)))
        return code;

    const ULONGLONG start = GetTickCount64();
    int code = Report(Shader_LoadPreset(options.preset.c_str()));
    if (code == SHADER_OK)
        Print(std::format(L"Ready after {:.1f} s", (GetTickCount64() - start) / 1000.0));

    const ULONGLONG displayed = GetTickCount64();
    float fps = 0;
    ShaderLayout last{};
    while (code == SHADER_OK && !g_stop && (options.seconds <= 0 || GetTickCount64() - displayed < options.seconds * 1000))
    {
        Sleep(100);
        float now = 0;
        code = Report(Shader_GetStatus(&now));
        if (now > 0)
            fps = now;
        ShaderLayout used{};
        if (Shader_GetLayout(&used) == SHADER_OK && std::memcmp(&used, &last, sizeof(used)) != 0)
        {
            last = used;
            Print(std::format(L"After {:.1f} s: image {},{},{},{}, pixel x{}, drawn at {},{},{},{}", (GetTickCount64() - start) / 1000.0,
                used.cropLeft, used.cropTop, used.cropWidth, used.cropHeight, used.pixelSize,
                used.destLeft, used.destTop, used.destWidth, used.destHeight));
        }
    }
    Print(std::format(L"Last measure: {:.1f} images per second", fps));
    const int stopped = Report(Shader_Stop());
    return code != SHADER_OK ? code : stopped;
}
