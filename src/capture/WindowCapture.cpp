#include "capture/WindowCapture.h"

#include "engine/renderer/Util/capture.desktop.interop.h"
#include "engine/renderer/Util/direct3d11.interop.h"

#include <dxgi.h>
#include <winrt/Windows.Foundation.Metadata.h>

#include <chrono>

namespace
{
    namespace capture = winrt::Windows::Graphics::Capture;

    // One image is being drawn while Windows writes the next ones.
    constexpr int BufferCount = 3;
    constexpr auto PixelFormat = winrt::Windows::Graphics::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized;

    bool HasSessionProperty(const wchar_t* name)
    {
        return winrt::Windows::Foundation::Metadata::ApiInformation::IsPropertyPresent(
            L"Windows.Graphics.Capture.GraphicsCaptureSession", name);
    }

    // Depends on the version of Windows, and never needed to capture.
    template <typename Work>
    void TrySet(const wchar_t* property, Work work)
    {
        try
        {
            if (HasSessionProperty(property))
                work();
        }
        catch (...)
        {
        }
    }
}

namespace shaderlayer
{
    bool WindowCapture::IsSupported() noexcept
    {
        try
        {
            return capture::GraphicsCaptureSession::IsSupported();
        }
        catch (...)
        {
            return false;
        }
    }

    WindowCapture::WindowCapture(HWND window, const winrt::com_ptr<ID3D11Device>& device) :
        m_frameEvent(std::make_shared<winrt::handle>(CreateEventW(nullptr, FALSE, FALSE, nullptr)))
    {
        if (!*m_frameEvent)
            winrt::throw_last_error();

        m_device = CreateDirect3DDevice(device.as<IDXGIDevice>().get());
        m_item = util::CreateCaptureItemForWindow(window);
        m_size = m_item.Size();
        m_pool = capture::Direct3D11CaptureFramePool::CreateFreeThreaded(m_device, PixelFormat, BufferCount, m_size);
        m_session = m_pool.CreateCaptureSession(m_item);

        TrySet(L"IsBorderRequired", [this] { m_session.IsBorderRequired(false); });
        TrySet(L"IsCursorCaptureEnabled", [this] { m_session.IsCursorCaptureEnabled(false); });
        // By default, Windows gives at most 60 images per second.
        TrySet(L"MinUpdateInterval", [this] { m_session.MinUpdateInterval(std::chrono::milliseconds(4)); });

        m_token = m_pool.FrameArrived([event = m_frameEvent](auto&&, auto&&) { SetEvent(event->get()); });
        m_session.StartCapture();
    }

    WindowCapture::~WindowCapture()
    {
        try
        {
            m_pool.FrameArrived(m_token);
            m_texture = nullptr;
            if (m_frame)
                m_frame.Close();
            m_session.Close();
            m_pool.Close();
        }
        catch (...)
        {
        }
    }

    bool WindowCapture::Update()
    {
        capture::Direct3D11CaptureFrame newest{ nullptr };
        while (auto frame = m_pool.TryGetNextFrame())
        {
            if (newest)
                newest.Close();
            newest = frame;
        }
        if (!newest)
            return false;

        m_texture = GetDXGIInterfaceFromObject<ID3D11Texture2D>(newest.Surface());
        if (m_frame)
            m_frame.Close();
        m_frame = newest;

        const auto size = newest.ContentSize();
        if ((size.Width != m_size.Width || size.Height != m_size.Height) && size.Width > 0 && size.Height > 0)
        {
            m_size = size;
            m_pool.Recreate(m_device, PixelFormat, BufferCount, m_size);
        }
        return true;
    }
}
