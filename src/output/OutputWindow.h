#pragma once

#include <Windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>

#include <winrt/base.h>

namespace shaderlayer
{
    // Window over the game, that lets the mouse through and never takes the focus. Created hidden.
    // It belongs to the thread that creates it, which must also process its messages.
    // The functions throw on failure.
    class OutputWindow
    {
    public:
        explicit OutputWindow(winrt::com_ptr<ID3D11Device> device);
        ~OutputWindow();

        OutputWindow(const OutputWindow&) = delete;
        OutputWindow& operator=(const OutputWindow&) = delete;

        // Moves the window, in screen pixels.
        void SetArea(const RECT& area);
        SIZE Size() const { return m_size; }

        // Shows it just above the window of the game, below the windows that were above the game.
        // To call often: does nothing if it is already there.
        void ShowAbove(HWND game);
        void Hide();

        ID3D11Texture2D* Texture() const { return m_texture.get(); }
        ID3D11RenderTargetView* Target() const { return m_target.get(); }
        void Present();

    private:
        void FreeBuffers();
        void CreateTarget();

        winrt::com_ptr<ID3D11Device> m_device;
        winrt::com_ptr<IDXGISwapChain1> m_swapChain;
        winrt::com_ptr<ID3D11Texture2D> m_texture;
        winrt::com_ptr<ID3D11RenderTargetView> m_target;
        HWND m_window = nullptr;
        RECT m_area{};
        SIZE m_size{ 1, 1 };
        bool m_visible = false;
        bool m_failed = false; // to log a failure once
    };
}
