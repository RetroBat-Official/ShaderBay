#include "output/Session.h"

#include "capture/WindowCapture.h"
#include "core/Com.h"
#include "core/Log.h"
#include "engine/renderer/Errors.h"
#include "engine/renderer/ShaderGlass.h"
#include "layout/AutoLayout.h"
#include "output/OutputWindow.h"

#include <dwmapi.h>

#include <chrono>
#include <format>

namespace
{
    using namespace std::chrono_literals;
    using Clock = std::chrono::steady_clock;

    // The shaders count their frames at this rate, whatever the game and the screen do.
    constexpr std::chrono::duration<double> ShaderFrame{ 1.0 / 60 };

    // Without a new image for this long, the last one is drawn again, for the animated shaders.
    constexpr auto RepeatDelay = 20ms;

    constexpr auto FirstImageLimit = 5s;
    constexpr DWORD WaitMs = 5;

    // A preset is tried on the whole window while the image is not measured. This only keeps the
    // textures small.
    constexpr float TrialPixelSize = 4;

    winrt::com_ptr<ID3D11Device> CreateDevice()
    {
        winrt::com_ptr<ID3D11Device> device;
        CheckGraphics(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            nullptr, 0, D3D11_SDK_VERSION, device.put(), nullptr, nullptr));
        return device;
    }

    // Used by every session, one after the other: Windows does not free all that it allocates when
    // a new device captures a window. Replaced only after a failure of the graphics card.
    winrt::com_ptr<ID3D11Device> SharedDevice()
    {
        static std::mutex mutex;
        static auto& device = *new winrt::com_ptr<ID3D11Device>; // never destroyed
        const std::lock_guard lock(mutex);
        if (!device || FAILED(device->GetDeviceRemovedReason()))
        {
            device = nullptr;
            device = CreateDevice();
        }
        return device;
    }

    // Client area of the game on the screen. Empty if the game is not visible.
    RECT ClientArea(HWND game)
    {
        RECT client{};
        POINT origin{};
        if (!IsWindowVisible(game) || IsIconic(game) || !GetClientRect(game, &client) || !ClientToScreen(game, &origin))
            return {};
        OffsetRect(&client, origin.x, origin.y);
        return client;
    }

    // Client area of the game in the captured texture, which starts at the visible frame of the window.
    std::optional<RECT> CapturedArea(HWND game, RECT client)
    {
        RECT frame{};
        if (FAILED(DwmGetWindowAttribute(game, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof(frame))))
            return std::nullopt;
        OffsetRect(&client, -frame.left, -frame.top);
        return client;
    }

    ShaderLayout WholeWindow(SIZE size, float pixelSize)
    {
        return { 0, 0, size.cx, size.cy, pixelSize, 0, 0, size.cx, size.cy };
    }

    // captured is the client area of the game in the texture.
    Geometry FindGeometry(ID3D11Texture2D* texture, const RECT& captured, const ShaderLayout& layout, SIZE output)
    {
        D3D11_TEXTURE2D_DESC desc{};
        texture->GetDesc(&desc);

        Geometry geometry;
        geometry.input = { static_cast<LONG>(desc.Width), static_cast<LONG>(desc.Height) };
        geometry.output = output;
        geometry.crop = { layout.cropLeft, layout.cropTop, layout.cropLeft + layout.cropWidth, layout.cropTop + layout.cropHeight };
        geometry.dest = { layout.destLeft, layout.destTop, layout.destLeft + layout.destWidth, layout.destTop + layout.destHeight };
        geometry.pixelSize = layout.pixelSize;
        OffsetRect(&geometry.crop, captured.left, captured.top);
        return geometry;
    }
}

namespace shaderlayer
{
    Session::Session(HWND game) : m_game(game), m_wake(CreateEventW(nullptr, FALSE, FALSE, nullptr))
    {
        if (!m_wake)
            winrt::throw_last_error();
    }

    Session::~Session()
    {
        Stop();
    }

    Result Session::Start()
    {
        auto started = m_started.get_future();
        m_thread = std::thread(&Session::Run, this);
        return started.get();
    }

    void Session::Stop()
    {
        m_stop = true;
        SetEvent(m_wake.get());
        if (m_thread.joinable())
            m_thread.join();
    }

    Result Session::Show(std::unique_ptr<PresetDef> preset)
    {
        std::future<Result> answer;
        {
            const std::lock_guard lock(m_mutex);
            if (m_ended)
                return Fail(SHADER_NOT_RUNNING, m_end.Ok() ? L"The session was stopped." : m_end.message);
            m_request = std::make_unique<Request>();
            m_request->preset = std::move(preset);
            answer = m_request->answer.get_future();
        }
        SetEvent(m_wake.get());
        return answer.get();
    }

    void Session::SetLayout(const LayoutChoice& layout)
    {
        const std::lock_guard lock(m_mutex);
        m_layout = layout;
        ++m_layoutRevision;
        m_usedLayout.reset();
    }

    std::optional<ShaderLayout> Session::UsedLayout()
    {
        const std::lock_guard lock(m_mutex);
        return m_usedLayout;
    }

    Result Session::Status(float& fps)
    {
        const std::lock_guard lock(m_mutex);
        fps = m_ended ? 0 : m_fps.load();
        return m_ended ? Fail(SHADER_NOT_RUNNING, m_end.message) : Result{};
    }

    void Session::Run() noexcept
    {
        bool started = false;
        Result end;
        std::unique_ptr<Request> request;
        try
        {
            // Physical pixels, whatever the host chose.
            SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
            UseComForever();

            const auto device = SharedDevice();
            winrt::com_ptr<ID3D11DeviceContext> context;
            device->GetImmediateContext(context.put());
            WindowCapture capture(m_game, device);
            OutputWindow output(device);
            std::unique_ptr<ShaderGlass> shader;
            std::unique_ptr<AutoLayout> measuring;

            started = true;
            m_started.set_value({});

            std::unique_ptr<ShaderGlass> newShader;
            const auto answer = [&](Result result)
            {
                newShader = nullptr;
                if (request)
                    request->answer.set_value(std::move(result));
                request = nullptr;
            };

            const auto startTime = Clock::now();
            auto requestTime = startTime;
            auto lastImage = startTime;
            auto fpsTime = startTime;
            int fpsImages = 0;
            int lastFrame = -1;
            bool displayed = false;

            while (!m_stop)
            {
                const HANDLE events[] = { m_wake.get(), capture.FrameEvent() };
                MsgWaitForMultipleObjectsEx(2, events, WaitMs, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
                MSG message;
                while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
                    DispatchMessageW(&message);

                if (!IsWindow(m_game))
                {
                    end = Fail(SHADER_NOT_RUNNING, L"The window of the game was closed.");
                    break;
                }

                LayoutChoice choice;
                int revision = 0;
                {
                    const std::lock_guard lock(m_mutex);
                    choice = m_layout;
                    revision = m_layoutRevision;
                    if (m_request)
                    {
                        request = std::move(m_request);
                        requestTime = Clock::now();
                    }
                }

                const auto now = Clock::now();
                const bool newImage = capture.Update();
                if (newImage)
                    lastImage = now;

                // The previous preset stays in use until the new one has drawn an image.
                if (request && !newShader)
                {
                    try
                    {
                        newShader = std::make_unique<ShaderGlass>(device, context, std::move(request->preset));
                    }
                    catch (...)
                    {
                        CheckGraphics(device->GetDeviceRemovedReason());
                        answer(ResultOfException(SHADER_PRESET_FAILED));
                    }
                }

                const RECT area = ClientArea(m_game);
                const bool visible = !IsRectEmpty(&area) && capture.Texture() != nullptr;
                if (request && !visible && now - requestTime > FirstImageLimit)
                    answer(Fail(SHADER_CAPTURE_FAILED, L"Windows gives no image of the game, or its window is hidden."));
                const auto captured = CapturedArea(m_game, area);
                if (!visible || !captured)
                {
                    output.Hide();
                    displayed = false;
                    continue;
                }

                if (!choice.automatic)
                    measuring = nullptr;
                else if (!measuring || measuring->Options() != choice.automatic.get())
                    measuring = std::make_unique<AutoLayout>(device, choice.automatic);
                if (measuring)
                    measuring->Update(capture.Texture(), *captured);

                // Until the image is measured, the game stays visible as it is.
                const bool measured = !measuring || measuring->Layout();
                if (!measured)
                {
                    output.Hide();
                    displayed = false;
                }

                if (!newShader && (!shader || !measured))
                    continue;
                if (displayed)
                    output.ShowAbove(m_game); // the game moves above it when it takes the focus

                const int frame = static_cast<int>((now - startTime) / ShaderFrame);
                const bool repeat = frame != lastFrame && now - lastImage >= RepeatDelay;
                if (!newImage && !repeat && !newShader && displayed)
                    continue;
                lastFrame = frame;

                output.SetArea(area);
                ShaderLayout layout;
                if (!measured)
                    layout = WholeWindow(output.Size(), TrialPixelSize);
                else if (measuring)
                    layout = *measuring->Layout();
                else
                    layout = choice.manual.value_or(WholeWindow(output.Size(), 1));
                const Geometry geometry = FindGeometry(capture.Texture(), *captured, layout, output.Size());

                const auto show = [&]
                {
                    output.Present();
                    if (!displayed)
                        output.ShowAbove(m_game);
                    displayed = true;
                    const std::lock_guard lock(m_mutex);
                    // Not if the host has just asked for something else.
                    if (m_layoutRevision == revision)
                        m_usedLayout = layout;
                };

                if (newShader)
                {
                    try
                    {
                        newShader->Render(capture.Texture(), geometry, output.Texture(), output.Target(), frame);
                        shader = std::move(newShader);
                        if (measured)
                            show();
                        answer({});
                        fpsTime = now;
                        fpsImages = 0;
                    }
                    catch (...)
                    {
                        CheckGraphics(device->GetDeviceRemovedReason());
                        answer(ResultOfException(SHADER_PRESET_FAILED));
                    }
                    continue;
                }

                shader->Render(capture.Texture(), geometry, output.Texture(), output.Target(), frame);
                show();
                ++fpsImages;
                if (now - fpsTime >= 1s)
                {
                    m_fps = static_cast<float>(fpsImages / std::chrono::duration<double>(now - fpsTime).count());
                    fpsTime = now;
                    fpsImages = 0;
                }
            }

            answer(Fail(SHADER_NOT_RUNNING, end.Ok() ? L"The session was stopped." : end.message));
        }
        catch (...)
        {
            end = ResultOfException(SHADER_CAPTURE_FAILED);
            if (request)
                request->answer.set_value(end);
        }

        if (!end.Ok())
            log::Write(end.code == SHADER_NOT_RUNNING ? SHADER_LOG_INFO : SHADER_LOG_ERROR, L"Session ended: " + end.message);

        std::unique_ptr<Request> late;
        {
            const std::lock_guard lock(m_mutex);
            m_ended = true;
            m_end = end;
            late = std::move(m_request);
        }
        if (late)
            late->answer.set_value(Fail(SHADER_NOT_RUNNING, L"The session ended."));
        if (!started)
            m_started.set_value(end);
    }
}
