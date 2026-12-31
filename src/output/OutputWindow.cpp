#include "output/OutputWindow.h"

#include "Api.h"
#include "Product.h"
#include "core/Log.h"
#include "engine/renderer/Errors.h"

#include <dwmapi.h>

#include <format>

extern "C" IMAGE_DOS_HEADER __ImageBase; // this module: the DLL, or the program of the tests

namespace
{
    constexpr wchar_t ClassName[] = L"" PRODUCT_NAME L".Output";
    constexpr UINT PlacementFlags = SWP_NOACTIVATE | SWP_NOOWNERZORDER;

    LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        switch (message)
        {
        case WM_NCHITTEST:
            return HTTRANSPARENT;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_ERASEBKGND:
            return 1;
        case WM_CLOSE:
            return 0;
        default:
            return DefWindowProcW(window, message, wParam, lParam);
        }
    }

    HINSTANCE Module()
    {
        return reinterpret_cast<HINSTANCE>(&__ImageBase);
    }

    bool IsTopmost(HWND window)
    {
        return (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
    }

    // The first window above this one that is really displayed.
    HWND VisibleWindowAbove(HWND window)
    {
        for (HWND w = GetWindow(window, GW_HWNDPREV); w != nullptr; w = GetWindow(w, GW_HWNDPREV))
        {
            DWORD cloaked = 0;
            if (IsWindowVisible(w) && (FAILED(DwmGetWindowAttribute(w, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) || cloaked == 0))
                return w;
        }
        return nullptr;
    }
}

namespace shaderlayer
{
    OutputWindow::OutputWindow(winrt::com_ptr<ID3D11Device> device) : m_device(std::move(device))
    {
        WNDCLASSEXW windowClass{ sizeof(windowClass) };
        windowClass.lpfnWndProc = WindowProc;
        windowClass.hInstance = Module();
        windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        windowClass.lpszClassName = ClassName;
        if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
            winrt::throw_last_error();

        winrt::com_ptr<IDXGIAdapter> adapter;
        CheckGraphics(m_device.as<IDXGIDevice>()->GetAdapter(adapter.put()));
        winrt::com_ptr<IDXGIFactory2> factory;
        CheckGraphics(adapter->GetParent(IID_PPV_ARGS(factory.put())));

        // Layered and transparent: the mouse goes to the windows below, even in other processes.
        m_window = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
            ClassName, L"" PRODUCT_NAME, WS_POPUP, 0, 0, m_size.cx, m_size.cy, nullptr, nullptr, Module(), nullptr);
        if (m_window == nullptr)
            winrt::throw_last_error();

        try
        {
            SetLayeredWindowAttributes(m_window, 0, 255, LWA_ALPHA);

            DXGI_SWAP_CHAIN_DESC1 desc{};
            desc.Width = m_size.cx;
            desc.Height = m_size.cy;
            desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
            desc.BufferCount = 3;
            desc.Scaling = DXGI_SCALING_NONE;
            desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
            desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
            CheckGraphics(factory->CreateSwapChainForHwnd(m_device.get(), m_window, &desc, nullptr, nullptr, m_swapChain.put()));
            factory->MakeWindowAssociation(m_window, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);
            CreateTarget();
        }
        catch (...)
        {
            DestroyWindow(m_window);
            throw;
        }
    }

    OutputWindow::~OutputWindow()
    {
        m_target = nullptr;
        m_texture = nullptr;
        FreeBuffers();
        m_swapChain = nullptr;
        DestroyWindow(m_window);
        UnregisterClassW(ClassName, Module());
    }

    // Direct3D only frees the old buffers once nothing refers to them.
    void OutputWindow::FreeBuffers()
    {
        winrt::com_ptr<ID3D11DeviceContext> context;
        m_device->GetImmediateContext(context.put());
        context->ClearState();
        context->Flush();
    }

    void OutputWindow::CreateTarget()
    {
        CheckGraphics(m_swapChain->GetBuffer(0, IID_PPV_ARGS(m_texture.put())));
        CheckGraphics(m_device->CreateRenderTargetView(m_texture.get(), nullptr, m_target.put()));
    }

    void OutputWindow::SetArea(const RECT& area)
    {
        if (EqualRect(&area, &m_area) || area.right <= area.left || area.bottom <= area.top)
            return;

        const SIZE size{ area.right - area.left, area.bottom - area.top };
        SetWindowPos(m_window, nullptr, area.left, area.top, size.cx, size.cy, PlacementFlags | SWP_NOZORDER);
        m_area = area;
        if (size.cx == m_size.cx && size.cy == m_size.cy)
            return;

        m_target = nullptr;
        m_texture = nullptr;
        FreeBuffers();
        CheckGraphics(m_swapChain->ResizeBuffers(0, size.cx, size.cy, DXGI_FORMAT_UNKNOWN, 0));
        m_size = size;
        CreateTarget();
    }

    void OutputWindow::ShowAbove(HWND game)
    {
        if (m_visible && VisibleWindowAbove(game) == m_window)
            return;

        const auto place = [this](HWND after)
        {
            return SetWindowPos(m_window, after, 0, 0, 0, 0, PlacementFlags | SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW) != FALSE;
        };
        m_visible = true;

        // A window becomes topmost or stops being so with the one it is placed after. Both must
        // be of the same kind as the game, or this window would cover the whole desktop.
        const HWND above = GetWindow(game, GW_HWNDPREV);
        if (above != nullptr && above != m_window && IsTopmost(above) == IsTopmost(game) && place(above))
            return;

        // No window to be placed after, or it has just been destroyed. A window that is not topmost
        // goes through this state, because Windows can refuse to place it above the active one.
        const bool placed = place(HWND_TOPMOST) && (IsTopmost(game) || place(HWND_NOTOPMOST));
        if (!placed && !m_failed)
            log::Write(SHADER_LOG_WARNING, std::format(L"The window cannot be placed above the game: error {}.", GetLastError()));
        m_failed = !placed;
    }

    void OutputWindow::Hide()
    {
        if (m_visible)
            ShowWindow(m_window, SW_HIDE);
        m_visible = false;
    }

    void OutputWindow::Present()
    {
        CheckGraphics(m_swapChain->Present(0, 0));
    }
}
