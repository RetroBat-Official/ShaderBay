#pragma once

#include "Api.h"

#include <string>
#include <utility>

namespace shaderlayer
{
    // One of the SHADER_* codes, and the reason when it is not SHADER_OK.
    struct Result
    {
        int code = SHADER_OK;
        std::wstring message;

        bool Ok() const { return code == SHADER_OK; }
    };

    inline Result Fail(int code, std::wstring message)
    {
        return { code, std::move(message) };
    }

    // Turns the exception being handled into a result. Call it only from a catch block.
    Result ResultOfException(int defaultCode) noexcept;
}
