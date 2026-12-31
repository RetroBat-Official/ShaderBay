#pragma once

#include <string_view>

namespace shaderlayer::log
{
    // Uses the SHADER_LOG_* levels. A null path closes the file.
    bool Open(const wchar_t* path, int level) noexcept;

    // Does nothing without a file. Never throws and never reports a failure.
    void Write(int level, std::wstring_view message) noexcept;
}
