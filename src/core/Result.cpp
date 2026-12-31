#include "core/Result.h"

#include "engine/compiler/ShaderGC.h"
#include "engine/renderer/Errors.h"

#include <Windows.h>
#include <winrt/base.h>

#include <format>
#include <string_view>

namespace
{
    std::wstring ToWide(std::string_view text)
    {
        const int length = static_cast<int>(text.size());
        const int size = MultiByteToWideChar(CP_ACP, 0, text.data(), length, nullptr, 0);
        std::wstring result(static_cast<size_t>(size), L'\0');
        MultiByteToWideChar(CP_ACP, 0, text.data(), length, result.data(), size);
        return result;
    }
}

namespace shaderlayer
{
    Result ResultOfException(int defaultCode) noexcept
    {
        try
        {
            try
            {
                throw;
            }
            catch (const winrt::hresult_error& error)
            {
                return Fail(defaultCode, std::format(L"Windows error 0x{:08X}: {}",
                    static_cast<uint32_t>(error.code().value), std::wstring_view(error.message())));
            }
            catch (const file_error& error)
            {
                return Fail(SHADER_PRESET_NOT_FOUND, ToWide(error.what()));
            }
            catch (const graphics_error& error)
            {
                return Fail(SHADER_GRAPHICS_FAILED, ToWide(error.what()));
            }
            catch (const std::exception& error)
            {
                return Fail(defaultCode, ToWide(error.what()));
            }
            catch (...)
            {
                return Fail(SHADER_INTERNAL, L"Unexpected error.");
            }
        }
        catch (...)
        {
            return { SHADER_INTERNAL, {} };
        }
    }
}
