#include "layout/AutoLayout.h"

#include "core/Log.h"
#include "engine/renderer/Errors.h"

#include <format>

namespace
{
    using namespace std::chrono_literals;

    constexpr auto Interval = 1s;

    // The modes of the machine make each measure reliable, so they can be close to each other.
    constexpr auto ModeInterval = 200ms;
    constexpr auto ModeShortInterval = 30ms;
    constexpr auto NarrowerInterval = 80ms; // to confirm a mode inside the current one

    constexpr auto ShortInterval = 300ms; // until the image is known, and to confirm a change
}

namespace shaderlayer
{
    AutoLayout::AutoLayout(winrt::com_ptr<ID3D11Device> device, std::shared_ptr<const AutoLayoutOptions> options) :
        m_device(std::move(device)), m_options(std::move(options)), m_filter(m_options->pixelSize > 0)
    {
        m_device->GetImmediateContext(m_context.put());
    }

    AutoLayout::~AutoLayout()
    {
        if (m_reading.valid())
        {
            m_reading.wait(); // a few milliseconds
            m_context->Unmap(m_copy.get(), 0);
        }
    }

    void AutoLayout::Update(ID3D11Texture2D* texture, const RECT& client)
    {
        if (m_reading.valid())
        {
            if (m_reading.wait_for(0s) == std::future_status::ready)
                EndReading();
            return;
        }
        if (m_copying)
        {
            StartReading();
            return;
        }

        const SIZE size{ client.right - client.left, client.bottom - client.top };
        if (size.cx != m_size.cx || size.cy != m_size.cy)
        {
            // Nothing known about the previous window size is still true.
            m_filter = MeasureFilter(m_options->pixelSize > 0);
            m_layout.reset();
            m_changing = false;
            m_narrower = false;
            m_drawn = false;
            m_copy = nullptr;
            m_size = size;
            m_modes = PlaceModes(m_options->modes, size.cx, size.cy);
            m_opening.reset();
            if (m_options->bezel)
                m_opening = FitStretchedOpening(m_options->bezel->View(), size.cx, size.cy, m_options->aspect);
            m_next = {};
        }
        if (Clock::now() >= m_next)
            StartCopy(texture, client);
    }

    void AutoLayout::StartCopy(ID3D11Texture2D* texture, const RECT& client)
    {
        D3D11_TEXTURE2D_DESC desc{};
        texture->GetDesc(&desc);
        // The capture has not followed the size of the window yet.
        if (client.left < 0 || client.top < 0 || client.right > static_cast<LONG>(desc.Width) || client.bottom > static_cast<LONG>(desc.Height))
            return;

        if (!m_copy)
        {
            desc.Width = m_size.cx;
            desc.Height = m_size.cy;
            desc.Usage = D3D11_USAGE_STAGING;
            desc.BindFlags = 0;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            desc.MiscFlags = 0;
            CheckGraphics(m_device->CreateTexture2D(&desc, nullptr, m_copy.put()));
        }
        const D3D11_BOX box{ static_cast<UINT>(client.left), static_cast<UINT>(client.top), 0,
            static_cast<UINT>(client.right), static_cast<UINT>(client.bottom), 1 };
        m_context->CopySubresourceRegion(m_copy.get(), 0, 0, 0, 0, texture, 0, &box);
        m_copying = true;
        m_copyTime = Clock::now();
        PlanNext();
    }

    void AutoLayout::PlanNext()
    {
        const bool settled = m_layout && !m_changing;
        if (settled && m_options->interval > 0ms)
            m_next = m_copyTime + m_options->interval;
        else if (m_modes.empty())
            m_next = m_copyTime + (settled ? Interval : ShortInterval);
        else
            m_next = m_copyTime + (settled ? ModeInterval : m_narrower ? NarrowerInterval : ModeShortInterval);
    }

    void AutoLayout::StartReading()
    {
        D3D11_MAPPED_SUBRESOURCE mapped{};
        const HRESULT code = m_context->Map(m_copy.get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
        if (code == DXGI_ERROR_WAS_STILL_DRAWING)
            return;
        CheckGraphics(code);
        m_copying = false;

        const PixelView view{ static_cast<const uint32_t*>(mapped.pData), m_size.cx, m_size.cy, static_cast<int>(mapped.RowPitch / 4) };
        try
        {
            m_reading = std::async(std::launch::async, [view] { return FindDrawing(view); });
        }
        catch (...)
        {
            m_context->Unmap(m_copy.get(), 0);
            throw;
        }
    }

    void AutoLayout::EndReading()
    {
        m_context->Unmap(m_copy.get(), 0);
        const Drawing drawing = m_reading.get();
        if (drawing.width > 0 && !m_drawn)
        {
            m_drawn = true;
            log::Write(SHADER_LOG_INFO, std::format(L"First drawing in {}x{}: {},{} {}x{}", m_size.cx, m_size.cy,
                drawing.left, drawing.top, drawing.width, drawing.height));
        }
        auto measure = FindMode(drawing, m_modes, m_filter.Result(), m_options->pixelSize == 0);
        const bool isMode = measure.has_value();
        if (!isMode)
            measure = MeasureImage(drawing);
        if (m_filter.Add(measure, isMode))
            ComputeLayout();
        m_changing = isMode && m_filter.Result() != measure;
        // A dark scene can look like a narrower mode for a moment: leave it more time.
        m_narrower = m_changing && m_filter.Result() && measure->IsInside(*m_filter.Result());
        PlanNext(); // sooner if a change has just been seen
    }

    void AutoLayout::ComputeLayout()
    {
        const Measure& image = *m_filter.Result();

        const Area dest = AddMargin(m_opening.value_or(FitShape({ 0, 0, m_size.cx, m_size.cy }, m_options->aspect)),
            m_options->margin, m_options->aspect);

        const float pixelSize = m_options->pixelSize > 0 ? m_options->pixelSize : static_cast<float>(image.pixelSize);
        m_layout = ShaderLayout{ image.left, image.top, image.width, image.height, pixelSize, dest.left, dest.top, dest.width, dest.height };
        log::Write(SHADER_LOG_INFO, std::format(L"Measured in {}x{}: image {},{} {}x{}, pixel x{}, drawn at {},{} {}x{}{}", m_size.cx, m_size.cy,
            image.left, image.top, image.width, image.height, pixelSize, dest.left, dest.top, dest.width, dest.height, m_opening ? L" in the bezel" : L""));
    }
}
