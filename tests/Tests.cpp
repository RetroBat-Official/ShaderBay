// Tests of the DLL through its C interface. The session tests show a small window, without
// taking the focus, and read the colors on the screen.

#include "Api.h"

#include <Windows.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <functional>
#include <future>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

namespace
{
    int g_failures = 0;

    void Expect(bool condition, const char* text, int line)
    {
        if (condition)
            return;
        ++g_failures;
        wchar_t error[4096]{};
        Shader_GetLastError(error, 4096);
        std::printf("FAILED line %d: %s (last error: %ls)\n", line, text, error);
    }
#define EXPECT(condition) Expect((condition), #condition, __LINE__)

    constexpr COLORREF Red = RGB(255, 0, 0);
    constexpr COLORREF Blue = RGB(0, 0, 255);
    constexpr COLORREF Green = RGB(0, 255, 0);
    constexpr COLORREF Black = RGB(0, 0, 0);

    std::wstring Data(const wchar_t* name) { return std::wstring(TEST_DATA_DIR) + name; }

    void Fill(HDC dc, RECT area, COLORREF color)
    {
        const HBRUSH brush = CreateSolidBrush(color);
        FillRect(dc, &area, brush);
        DeleteObject(brush);
    }

    // A red rectangle with a green left half, 160x120 at 40,20.
    void PaintTwoColors(HDC dc)
    {
        Fill(dc, { 40, 20, 120, 140 }, Green);
        Fill(dc, { 120, 20, 200, 140 }, Red);
    }

    // A game, on a black window.
    class Game
    {
    public:
        // Several tests can run at the same time, in different places.
        explicit Game(int left, SIZE size = { 240, 160 }, std::function<void(HDC)> paint = PaintTwoColors) :
            m_size(size), m_paint(std::move(paint))
        {
            std::promise<HWND> created;
            auto window = created.get_future();
            m_thread = std::thread([this, &created, left]
            {
                WNDCLASSW windowClass{};
                windowClass.lpfnWndProc = Proc;
                windowClass.hInstance = GetModuleHandleW(nullptr);
                windowClass.lpszClassName = L"ShaderTestGame";
                RegisterClassW(&windowClass);
                const HWND handle = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, windowClass.lpszClassName,
                    L"Shader test", WS_POPUP, left, 40, m_size.cx, m_size.cy, nullptr, nullptr, windowClass.hInstance, this);
                ShowWindow(handle, SW_SHOWNOACTIVATE);
                UpdateWindow(handle);
                created.set_value(handle);
                MSG message;
                while (GetMessageW(&message, nullptr, 0, 0) > 0)
                    DispatchMessageW(&message);
            });
            m_window = window.get();
        }
        ~Game() { Close(); }

        void Close()
        {
            if (m_thread.joinable())
            {
                PostMessageW(m_window, WM_CLOSE, 0, 0);
                m_thread.join();
            }
        }
        HWND Window() const { return m_window; }
        void Repaint() const { InvalidateRect(m_window, nullptr, FALSE); }

        // What the user sees at this point of the window.
        COLORREF Seen(int x, int y) const
        {
            POINT point{ x, y };
            ClientToScreen(m_window, &point);
            const HDC screen = GetDC(nullptr);
            const COLORREF color = GetPixel(screen, point.x, point.y);
            ReleaseDC(nullptr, screen);
            return color;
        }

        // The screen changes a few milliseconds after the calls.
        bool Shows(int x, int y, COLORREF color) const
        {
            COLORREF seen = 0;
            for (int i = 0; i < 400; ++i)
            {
                seen = Seen(x, y);
                if (seen == color)
                    return true;
                Sleep(5);
            }
            ShaderLayout used{};
            const int layout = Shader_GetLayout(&used);
            const HWND above = GetWindow(m_window, GW_HWNDPREV);
            wchar_t name[80]{};
            GetClassNameW(above, name, 80);
            std::printf("At %d,%d: %06lX instead of %06lX (BGR). Status %d, layout %d, above the game: %ls, visible %d\n",
                x, y, seen, color, Shader_GetStatus(nullptr), layout, name, IsWindowVisible(above));
            return false;
        }

    private:
        static LRESULT CALLBACK Proc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
        {
            if (message == WM_NCCREATE)
                SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams));
            if (message == WM_DESTROY)
                PostQuitMessage(0);
            if (message != WM_PAINT)
                return DefWindowProcW(window, message, wParam, lParam);

            PAINTSTRUCT paint;
            const HDC dc = BeginPaint(window, &paint);
            const auto game = reinterpret_cast<const Game*>(GetWindowLongPtrW(window, GWLP_USERDATA));
            Fill(dc, { 0, 0, game->m_size.cx, game->m_size.cy }, Black);
            game->m_paint(dc);
            EndPaint(window, &paint);
            return 0;
        }

        const SIZE m_size;
        const std::function<void(HDC)> m_paint;
        std::thread m_thread;
        HWND m_window = nullptr;
    };

    // The image of the game, enlarged to the whole height of the window: 0 to 220, then black.
    constexpr ShaderLayout Enlarged{ 40, 20, 160, 120, 4, 0, 0, 220, 160 };

    void TestArguments()
    {
        EXPECT(Shader_GetStatus(nullptr) == SHADER_NOT_RUNNING);
        EXPECT(Shader_Stop() == SHADER_OK);
        EXPECT(Shader_Start(nullptr) == SHADER_WINDOW_NOT_FOUND);
        EXPECT(Shader_Start(reinterpret_cast<void*>(static_cast<ULONG_PTR>(0x7FFFFFF0))) == SHADER_WINDOW_NOT_FOUND);
        EXPECT(Shader_LoadPreset(nullptr) == SHADER_BAD_ARGUMENT);
        EXPECT(Shader_LoadPreset(L"") == SHADER_BAD_ARGUMENT);
        EXPECT(Shader_LoadPreset(L"C:\\absent.glslp") == SHADER_BAD_ARGUMENT);
        EXPECT(Shader_LoadPreset(L"C:\\absent.slangp") == SHADER_PRESET_NOT_FOUND);
        EXPECT(Shader_PreparePreset(nullptr) == SHADER_BAD_ARGUMENT);
        EXPECT(Shader_PreparePreset(L"C:\\absent.slangp") == SHADER_PRESET_NOT_FOUND);

        wchar_t text[256]{};
        EXPECT(Shader_GetLastError(text, 256) == SHADER_OK && std::wstring_view(text).ends_with(L"absent.slangp"));
        wchar_t cut[5]{};
        EXPECT(Shader_GetLastError(cut, 5) == SHADER_OK && std::wstring_view(cut) == L"File");
        EXPECT(Shader_GetLastError(nullptr, 5) == SHADER_BAD_ARGUMENT);
        EXPECT(Shader_LoadPreset(Data(L"swap.slangp").c_str()) == SHADER_NOT_RUNNING);
        EXPECT(Shader_GetVersion(text, 256) == SHADER_OK && text[0] != 0);
        EXPECT(Shader_GetVersion(text, 2) == SHADER_BAD_ARGUMENT && text[0] == 0);
        EXPECT(Shader_SetLog(L"C:\\absent folder\\file.log", SHADER_LOG_INFO) == SHADER_BAD_ARGUMENT);
        EXPECT(Shader_SetLog(nullptr, SHADER_LOG_INFO) == SHADER_OK);

        ShaderLayout layout = Enlarged;
        EXPECT(Shader_SetLayout(&layout) == SHADER_OK);
        layout.cropWidth = 0;
        EXPECT(Shader_SetLayout(&layout) == SHADER_BAD_ARGUMENT);
        layout = Enlarged;
        layout.destHeight = 20000;
        EXPECT(Shader_SetLayout(&layout) == SHADER_BAD_ARGUMENT);
        layout = Enlarged;
        layout.pixelSize = 0;
        EXPECT(Shader_SetLayout(&layout) == SHADER_BAD_ARGUMENT);
        layout.pixelSize = 121;
        EXPECT(Shader_SetLayout(&layout) == SHADER_BAD_ARGUMENT);
        EXPECT(Shader_SetLayout(nullptr) == SHADER_OK);

        EXPECT(Shader_GetLayout(nullptr) == SHADER_BAD_ARGUMENT);
        EXPECT(Shader_GetLayout(&layout) == SHADER_NOT_RUNNING);
        EXPECT(Shader_SetAutoLayout(nullptr) == SHADER_BAD_ARGUMENT);
        ShaderAutoLayout automatic{ 4, 0, 0, nullptr, nullptr, 0 };
        EXPECT(Shader_SetAutoLayout(&automatic) == SHADER_BAD_ARGUMENT);
        automatic = { 4, 3, 0.5f, nullptr, nullptr, 0 };
        EXPECT(Shader_SetAutoLayout(&automatic) == SHADER_BAD_ARGUMENT);
        automatic = { 4, 3, 0, L"C:\\absent.png", nullptr, 0 };
        EXPECT(Shader_SetAutoLayout(&automatic) == SHADER_BAD_ARGUMENT);
        const std::wstring notPicture = Data(L"swap.slang");
        automatic.bezelPath = notPicture.c_str();
        EXPECT(Shader_SetAutoLayout(&automatic) == SHADER_BAD_ARGUMENT);
        const std::wstring bezel = Data(L"bezel.png");
        automatic.bezelPath = bezel.c_str();
        EXPECT(Shader_SetAutoLayout(&automatic) == SHADER_OK);
        automatic.modeCount = 1;
        EXPECT(Shader_SetAutoLayout(&automatic) == SHADER_BAD_ARGUMENT);
        const ShaderMode wrong{ 256, 0 };
        automatic.modes = &wrong;
        EXPECT(Shader_SetAutoLayout(&automatic) == SHADER_BAD_ARGUMENT);
        EXPECT(Shader_SetLayout(nullptr) == SHADER_OK);
    }

    // Waits for this layout: crop, pixel size, then destination.
    bool Uses(const ShaderLayout& expected)
    {
        ShaderLayout used{};
        int code = SHADER_OK;
        for (int i = 0; i < 500; ++i, Sleep(10))
        {
            code = Shader_GetLayout(&used);
            if (code == SHADER_OK && std::memcmp(&used, &expected, sizeof(used)) == 0)
                return true;
        }
        std::printf("Layout: code %d, %d,%d,%d,%d x%g to %d,%d,%d,%d\n", code, used.cropLeft, used.cropTop, used.cropWidth, used.cropHeight,
            used.pixelSize, used.destLeft, used.destTop, used.destWidth, used.destHeight);
        return false;
    }

    // A game that starts with a black screen, then changes its video mode.
    void TestAutomatic()
    {
        struct Mode { int columns, rows, size; };
        static std::atomic<Mode> mode; // no columns: black
        static std::atomic<bool> corner; // only draws a part of the image, at the top left
        const SIZE window{ 640, 480 };
        Game game(800, window, [window](HDC dc)
        {
            const Mode m = mode;
            const int left = (window.cx - m.columns * m.size) / 2;
            const int top = (window.cy - m.rows * m.size) / 2;
            for (int y = 0; y < m.rows; ++y)
            {
                for (int x = 0; x < m.columns; ++x)
                {
                    if (corner && (x < 5 || y < 5 || x > 20 || y > 20))
                        continue;
                    const bool border = x == 0 || y == 0 || x == m.columns - 1 || y == m.rows - 1;
                    const RECT cell{ left + x * m.size, top + y * m.size, left + (x + 1) * m.size, top + (y + 1) * m.size };
                    Fill(dc, cell, border || (x * 7 + y * 5) % 3 != 0 ? Red : Green);
                }
            }
        });

        const std::wstring bezel = Data(L"bezel.png");
        const ShaderAutoLayout automatic{ 4, 3, 0, bezel.c_str(), nullptr, 0 };
        EXPECT(Shader_SetAutoLayout(&automatic) == SHADER_OK);
        EXPECT(Shader_Start(game.Window()) == SHADER_OK);

        // The preset does not wait for the image.
        ShaderLayout used{};
        EXPECT(Shader_LoadPreset(Data(L"swap.slangp").c_str()) == SHADER_OK);
        EXPECT(Shader_GetLayout(&used) == SHADER_NOT_DISPLAYED);

        // The opening of the bezel is 520x400 at 60,30. Its corners are cut by 20 pixels, so the
        // largest 4:3 rectangle is about 503x377.
        mode = Mode{ 100, 80, 4 };
        game.Repaint();
        for (int i = 0; i < 500 && Shader_GetLayout(&used) != SHADER_OK; ++i)
            Sleep(10);
        EXPECT(used.cropLeft == 120 && used.cropTop == 80 && used.cropWidth == 400 && used.cropHeight == 320 && used.pixelSize == 4);
        EXPECT(std::abs(used.destWidth * 3 - used.destHeight * 4) <= 3);
        EXPECT(used.destLeft >= 60 && used.destTop >= 30 && used.destLeft + used.destWidth <= 580 && used.destTop + used.destHeight <= 430);
        EXPECT(used.destWidth >= 500 && used.destWidth <= 506);
        const int right = used.destLeft + used.destWidth;
        const int bottom = used.destTop + used.destHeight;
        EXPECT(game.Shows(used.destLeft, used.destTop, Blue));
        EXPECT(game.Shows(right - 1, bottom - 1, Blue));
        EXPECT(game.Shows(used.destLeft - 1, used.destTop, Black));
        EXPECT(game.Shows(right, bottom - 1, Black));

        // Without a bezel, then with another video mode.
        const ShaderAutoLayout full{ 4, 3, 0, nullptr, nullptr, 0 };
        EXPECT(Shader_SetAutoLayout(&full) == SHADER_OK);
        EXPECT(Uses({ 120, 80, 400, 320, 4, 0, 0, 640, 480 }));
        EXPECT(game.Shows(0, 0, Blue));
        mode = Mode{ 150, 100, 3 };
        game.Repaint();
        EXPECT(Uses({ 95, 90, 450, 300, 3, 0, 0, 640, 480 }));
        EXPECT(game.Shows(639, 479, Blue));

        // With the modes of the machine, a small object that is not centered is enough.
        const ShaderMode modes[] = { { 160, 120 }, { 200, 150 }, { 130, 150 } }; // x4, then x3 twice
        const ShaderAutoLayout known{ 4, 3, 0, nullptr, modes, 3 };
        corner = true;
        mode = Mode{ 200, 150, 3 };
        game.Repaint();
        EXPECT(Shader_SetAutoLayout(&known) == SHADER_OK);
        EXPECT(Uses({ 20, 15, 600, 450, 3, 0, 0, 640, 480 }));

        // A narrower mode with pixels of the same size.
        corner = false;
        mode = Mode{ 130, 150, 3 };
        const ULONGLONG repaint = GetTickCount64();
        game.Repaint();
        SendMessageW(game.Window(), WM_NULL, 0, 0);
        UpdateWindow(game.Window());
        const ULONGLONG changed = GetTickCount64();
        std::printf("Drawn in %llu ms\n", changed - repaint);
        EXPECT(Uses({ 125, 15, 390, 450, 3, 0, 0, 640, 480 }));
        std::printf("Narrower mode followed after %llu ms\n", GetTickCount64() - changed);

        // Given values replace the measures.
        const ShaderLayout manual{ 95, 90, 450, 300, 3, 100, 100, 450, 300 };
        EXPECT(Shader_SetLayout(&manual) == SHADER_OK);
        EXPECT(Uses(manual));
        EXPECT(game.Shows(50, 50, Black));

        EXPECT(Shader_Stop() == SHADER_OK);
        EXPECT(Shader_GetLayout(&used) == SHADER_NOT_RUNNING);
        EXPECT(Shader_SetLayout(nullptr) == SHADER_OK);
    }

    void TestSession()
    {
        const HWND focus = GetForegroundWindow();
        Game game(40);
        EXPECT(game.Shows(160, 80, Red));

        // Nothing is displayed before a preset.
        EXPECT(Shader_Start(game.Window()) == SHADER_OK);
        EXPECT(Shader_Start(game.Window()) == SHADER_ALREADY_RUNNING);
        Sleep(200);
        EXPECT(game.Seen(160, 80) == Red);

        // A preset that fails displays nothing either.
        EXPECT(Shader_LoadPreset(Data(L"missing-shader.slangp").c_str()) == SHADER_PRESET_NOT_FOUND);
        EXPECT(Shader_LoadPreset(Data(L"missing-texture.slangp").c_str()) == SHADER_PRESET_NOT_FOUND);
        EXPECT(Shader_LoadPreset(Data(L"broken.slangp").c_str()) == SHADER_PRESET_FAILED);
        EXPECT(Shader_LoadPreset(Data(L"empty.slangp").c_str()) == SHADER_PRESET_FAILED);
        EXPECT(game.Seen(160, 80) == Red);

        // Prepared in advance: the failure is given by the load, and the next one compiles again.
        const std::filesystem::path cache = std::filesystem::temp_directory_path() / std::format("shader-tests-{}", GetCurrentProcessId());
        EXPECT(Shader_SetCacheFolder(cache.c_str()) == SHADER_OK);
        EXPECT(Shader_PreparePreset(Data(L"missing-shader.slangp").c_str()) == SHADER_OK);
        EXPECT(Shader_LoadPreset(Data(L"missing-shader.slangp").c_str()) == SHADER_PRESET_NOT_FOUND);
        EXPECT(Shader_PreparePreset(Data(L"broken.slangp").c_str()) == SHADER_OK);

        // Default layout: the same place, with red and blue swapped. Another preset was prepared.
        EXPECT(Shader_LoadPreset(Data(L"swap.slangp").c_str()) == SHADER_OK);
        EXPECT(game.Shows(160, 80, Blue));

        // The same from the cache, then with damaged files that must be compiled again.
        size_t files = 0;
        for (const bool damaged : { false, true })
        {
            files = 0;
            for (const auto& file : std::filesystem::directory_iterator(cache))
            {
                ++files;
                EXPECT(file.path().extension() == L".dxbc");
                if (damaged)
                    std::filesystem::resize_file(file.path(), file.file_size() / 2);
            }
            EXPECT(files > 0);
            EXPECT(Shader_PreparePreset(Data(L"swap.slangp").c_str()) == SHADER_OK);
            EXPECT(Shader_LoadPreset(Data(L"swap.slangp").c_str()) == SHADER_OK);
            EXPECT(game.Shows(160, 80, Blue));
        }
        EXPECT(Shader_SetCacheFolder(nullptr) == SHADER_OK);
        EXPECT(Shader_PreparePreset(Data(L"empty.slangp").c_str()) == SHADER_OK); // replaces nothing
        EXPECT(Shader_LoadPreset(Data(L"swap.slangp").c_str()) == SHADER_OK);
        std::filesystem::remove_all(cache);
        EXPECT(game.Shows(160, 80, Blue));
        EXPECT(game.Shows(80, 80, Green));
        EXPECT(game.Shows(20, 10, Black));
        // Another program can take the focus during the test, but never this one.
        DWORD process = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &process);
        if (GetForegroundWindow() != focus)
            std::printf("The focus moved to process %lu, this one is %lu\n", process, GetCurrentProcessId());
        EXPECT(process != GetCurrentProcessId());

        // The preset stays after a failure.
        EXPECT(Shader_LoadPreset(Data(L"broken.slangp").c_str()) == SHADER_PRESET_FAILED);
        EXPECT(game.Shows(160, 80, Blue));

        // Crop and enlarge: every edge, to one pixel.
        EXPECT(Shader_SetLayout(&Enlarged) == SHADER_OK);
        EXPECT(game.Shows(0, 0, Green));
        EXPECT(game.Shows(109, 159, Green));
        EXPECT(game.Shows(110, 0, Blue));
        EXPECT(game.Shows(219, 159, Blue));
        EXPECT(game.Shows(220, 80, Black));

        // Another window that is above the game stays above the image.
        const HWND overlay = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"Static", L"",
            WS_POPUP | WS_VISIBLE | SS_WHITERECT, 40, 40, 30, 30, nullptr, nullptr, nullptr, nullptr);
        MSG message;
        for (int i = 0; i < 30; ++i, Sleep(20))
        {
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
                DispatchMessageW(&message);
        }
        EXPECT(game.Seen(15, 15) != Green);
        EXPECT(game.Shows(60, 80, Green));
        DestroyWindow(overlay);
        EXPECT(game.Shows(15, 15, Green));

        // The image follows the window.
        SetWindowPos(game.Window(), nullptr, 90, 70, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        EXPECT(game.Shows(219, 159, Blue));
        EXPECT(game.Shows(0, 0, Green));

        // It disappears with the window, and the reason is given.
        Sleep(1200);
        float fps = 0;
        EXPECT(Shader_GetStatus(&fps) == SHADER_OK && fps > 20);
        std::printf("%.1f images per second\n", fps);
        game.Close();
        int code = SHADER_OK;
        for (int i = 0; i < 100 && code == SHADER_OK; ++i, Sleep(20))
            code = Shader_GetStatus(nullptr);
        EXPECT(code == SHADER_NOT_RUNNING);
        wchar_t text[256]{};
        EXPECT(Shader_GetLastError(text, 256) == SHADER_OK && std::wstring_view(text).find(L"closed") != std::wstring_view::npos);
        EXPECT(Shader_Stop() == SHADER_OK);
        EXPECT(Shader_SetLayout(nullptr) == SHADER_OK);
    }

    void TestRestart()
    {
        Game game(500);
        const std::wstring preset = Data(L"swap.slangp");
        const auto resources = [] { return std::pair(GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS), [] { DWORD n = 0; GetProcessHandleCount(GetCurrentProcess(), &n); return n; }()); };
        std::pair<DWORD, DWORD> before{};

        for (int i = 0; i < 50 && g_failures == 0; ++i)
        {
            EXPECT(Shader_Start(game.Window()) == SHADER_OK);
            EXPECT(Shader_LoadPreset(preset.c_str()) == SHADER_OK);
            EXPECT(game.Shows(160, 80, Blue));
            EXPECT(Shader_Stop() == SHADER_OK);
            EXPECT(game.Shows(160, 80, Red));
            if (i == 9)
                before = resources(); // Windows and the driver keep some at first
            if (i % 10 == 9)
                std::printf("After %d: %lu handles\n", i + 1, resources().second);
        }
        const auto after = resources();
        std::printf("Windows: %lu then %lu, handles: %lu then %lu\n", before.first, after.first, before.second, after.second);
        EXPECT(after.first <= before.first + 2);
        // Windows sometimes keeps 2 handles per session, for an unknown reason. A real leak was 4 or more.
        EXPECT(after.second <= before.second + 100);

        // Stop does not wait for a preset that is being loaded.
        for (int i = 0; i < 20 && g_failures == 0; ++i)
        {
            EXPECT(Shader_Start(game.Window()) == SHADER_OK);
            auto load = std::async(std::launch::async, [&] { return Shader_LoadPreset(preset.c_str()); });
            Sleep(i * 5);
            EXPECT(Shader_Stop() == SHADER_OK);
            const int code = load.get();
            EXPECT(code == SHADER_OK || code == SHADER_NOT_RUNNING);
            EXPECT(game.Shows(160, 80, Red));
        }
    }
}

int wmain(int count, wchar_t** arguments)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const std::wstring_view name = count > 1 ? arguments[1] : L"";
    if (name.empty() || name == L"arguments")
        TestArguments();
    if (name.empty() || name == L"session")
        TestSession();
    if (name.empty() || name == L"restart")
        TestRestart();
    if (name.empty() || name == L"automatic")
        TestAutomatic();
    std::printf(g_failures == 0 ? "All passed\n" : "%d failures\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
