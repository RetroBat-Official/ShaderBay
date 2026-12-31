#include "layout/Bezel.h"

#include <Windows.h>
#include <wincodec.h>
#include <winrt/base.h>

#include <cmath>
#include <stdexcept>

namespace
{
    // Almost transparent pixels are part of the opening.
    constexpr uint32_t MaxAlpha = 2;

    constexpr int MinHeight = 200;
    constexpr UINT MaxSide = 16384;
}

namespace shaderlayer
{
    std::optional<Area> FitOpening(const PixelView& picture, double aspect)
    {
        const auto isOpen = [&](int x, int y)
        {
            return x >= 0 && y >= 0 && x < picture.width && y < picture.height
                && (picture.data[static_cast<size_t>(y) * picture.stride + x] >> 24) <= MaxAlpha;
        };

        int x = picture.width / 2;
        int y = picture.height / 2;
        if (!isOpen(x, y))
            return std::nullopt;

        int left = x;
        int right = x;
        int top = y;
        int bottom = y;
        while (isOpen(left - 1, y)) --left;
        while (isOpen(right + 1, y)) ++right;
        while (isOpen(x, top - 1)) --top;
        while (isOpen(x, bottom + 1)) ++bottom;

        // The corners of an opening are often rounded: reduce the rectangle until its border is clear.
        const Area opening{ left, top, right - left + 1, bottom - top + 1 };
        for (int height = opening.height; height >= MinHeight; --height)
        {
            const int width = static_cast<int>(std::lround(height * aspect));
            if (width < 1 || width > opening.width)
                continue;
            const Area fit{ left + (opening.width - width) / 2, top + (opening.height - height) / 2, width, height };
            bool clear = true;
            for (int i = 0; clear && i < width; ++i)
                clear = isOpen(fit.left + i, fit.top) && isOpen(fit.left + i, fit.top + height - 1);
            for (int i = 0; clear && i < height; ++i)
                clear = isOpen(fit.left, fit.top + i) && isOpen(fit.left + width - 1, fit.top + i);
            if (clear)
                return fit;
        }
        return std::nullopt;
    }

    std::optional<Area> FitStretchedOpening(const PixelView& picture, int width, int height, double aspect)
    {
        const double scaleX = static_cast<double>(width) / picture.width;
        const double scaleY = static_cast<double>(height) / picture.height;
        const auto fit = FitOpening(picture, aspect * scaleY / scaleX);
        if (!fit || (picture.width == width && picture.height == height))
            return fit;

        // Whole pixels inside the opening.
        const int left = static_cast<int>(std::ceil(fit->left * scaleX));
        const int top = static_cast<int>(std::ceil(fit->top * scaleY));
        return Area{ left, top, static_cast<int>((fit->left + fit->width) * scaleX) - left, static_cast<int>((fit->top + fit->height) * scaleY) - top };
    }

    Picture LoadPicture(const std::filesystem::path& path)
    {
        const auto factory = winrt::create_instance<IWICImagingFactory>(CLSID_WICImagingFactory);
        winrt::com_ptr<IWICBitmapDecoder> decoder;
        winrt::check_hresult(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
            WICDecodeMetadataCacheOnDemand, decoder.put()));
        winrt::com_ptr<IWICBitmapFrameDecode> frame;
        winrt::check_hresult(decoder->GetFrame(0, frame.put()));
        winrt::com_ptr<IWICFormatConverter> converter;
        winrt::check_hresult(factory->CreateFormatConverter(converter.put()));
        winrt::check_hresult(converter->Initialize(frame.get(), GUID_WICPixelFormat32bppBGRA,
            WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom));

        UINT width = 0;
        UINT height = 0;
        winrt::check_hresult(converter->GetSize(&width, &height));
        if (width == 0 || height == 0 || width > MaxSide || height > MaxSide)
            throw std::runtime_error("The picture has a wrong size.");

        Picture picture{ static_cast<int>(width), static_cast<int>(height), {} };
        picture.pixels.resize(static_cast<size_t>(width) * height);
        winrt::check_hresult(converter->CopyPixels(nullptr, width * 4, static_cast<UINT>(picture.pixels.size() * 4),
            reinterpret_cast<BYTE*>(picture.pixels.data())));
        return picture;
    }
}
