#pragma once

#include <Windows.h>
#include <d3d11.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>

#include <memory>

namespace shaderlayer
{
    // Captures a window with Windows.Graphics.Capture. Every function must be called on the thread
    // that owns the device context, and throws on failure.
    class WindowCapture
    {
    public:
        WindowCapture(HWND window, const winrt::com_ptr<ID3D11Device>& device);
        ~WindowCapture();

        WindowCapture(const WindowCapture&) = delete;
        WindowCapture& operator=(const WindowCapture&) = delete;

        static bool IsSupported() noexcept;

        // Signaled when an image arrives.
        HANDLE FrameEvent() const { return m_frameEvent->get(); }

        // Takes the newest image. False if there is no new one.
        bool Update();

        // Current image, valid until the next Update. Null before the first one.
        ID3D11Texture2D* Texture() const { return m_texture.get(); }

    private:
        winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice m_device{ nullptr };
        winrt::Windows::Graphics::Capture::GraphicsCaptureItem m_item{ nullptr };
        winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool m_pool{ nullptr };
        winrt::Windows::Graphics::Capture::GraphicsCaptureSession m_session{ nullptr };
        winrt::Windows::Graphics::Capture::Direct3D11CaptureFrame m_frame{ nullptr };
        winrt::Windows::Graphics::SizeInt32 m_size{};
        winrt::event_token m_token{};
        winrt::com_ptr<ID3D11Texture2D> m_texture;

        // Shared with the callback, which can still run while the capture is destroyed.
        std::shared_ptr<winrt::handle> m_frameEvent;
    };
}
