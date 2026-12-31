#pragma once

#include <Windows.h>

#include <cstdio>
#include <stdexcept>
#include <string>

// A Direct3D or DXGI call failed.
class graphics_error : public std::runtime_error
{
public:
    explicit graphics_error(HRESULT code) : std::runtime_error(Text(code)), code(code) { }

    const HRESULT code;

private:
    static std::string Text(HRESULT code)
    {
        char text[64];
        std::snprintf(text, sizeof(text), "Direct3D error 0x%08lX.", static_cast<unsigned long>(code));
        return text;
    }
};

inline void CheckGraphics(HRESULT code)
{
    if (FAILED(code))
        throw graphics_error(code);
}
