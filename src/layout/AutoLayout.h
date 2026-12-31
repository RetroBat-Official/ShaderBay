#pragma once

#include "Api.h"
#include "layout/Bezel.h"
#include "layout/ImageMeasure.h"

#include <Windows.h>
#include <d3d11.h>
#include <winrt/base.h>

#include <chrono>
#include <future>
#include <memory>
#include <optional>
#include <vector>

namespace shaderlayer
{
    // What the host asked for.
    struct AutoLayoutOptions
    {
        double aspect = 4.0 / 3;
        float pixelSize = 0; // 0: measured
        std::vector<ShaderMode> modes; // empty: unknown
        int margin = 0; // space to keep around the image
        std::chrono::milliseconds interval{}; // between two measures during the game, 0: automatic

        std::optional<Picture> bezel; // stretched to the window
    };

    // Measures the captured images from time to time, without making the rendering wait: the
    // graphics card copies the image, then another thread reads it.
    // Every function must be called on the thread that owns the device context.
    class AutoLayout
    {
    public:
        AutoLayout(winrt::com_ptr<ID3D11Device> device, std::shared_ptr<const AutoLayoutOptions> options);
        ~AutoLayout();

        AutoLayout(const AutoLayout&) = delete;
        AutoLayout& operator=(const AutoLayout&) = delete;

        const AutoLayoutOptions* Options() const { return m_options.get(); }

        // To call often. client is the client area of the game in this texture.
        void Update(ID3D11Texture2D* texture, const RECT& client);

        // Nothing until the image is known.
        const std::optional<ShaderLayout>& Layout() const { return m_layout; }

    private:
        using Clock = std::chrono::steady_clock;

        void StartCopy(ID3D11Texture2D* texture, const RECT& client);
        void StartReading();
        void PlanNext();
        void EndReading();
        void ComputeLayout();

        const winrt::com_ptr<ID3D11Device> m_device;
        const std::shared_ptr<const AutoLayoutOptions> m_options;
        winrt::com_ptr<ID3D11DeviceContext> m_context;

        winrt::com_ptr<ID3D11Texture2D> m_copy;
        SIZE m_size{};
        bool m_copying = false;
        std::future<Drawing> m_reading; // valid while the copy is mapped
        Clock::time_point m_next{};
        Clock::time_point m_copyTime;
        bool m_drawn = false; // something was seen in this window
        bool m_narrower = false; // the change is to a smaller area
        bool m_changing = false; // another mode was seen, and must be confirmed

        // In this window.
        std::vector<Measure> m_modes;
        std::optional<Area> m_opening;
        MeasureFilter m_filter;
        std::optional<ShaderLayout> m_layout;
    };
}
