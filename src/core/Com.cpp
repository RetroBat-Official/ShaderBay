#include "core/Com.h"

#include <Windows.h>
#include <combaseapi.h>
#include <winrt/base.h>

namespace shaderlayer
{
    void UseComForever()
    {
        static const HRESULT result = []
        {
            CO_MTA_USAGE_COOKIE cookie{};
            return CoIncrementMTAUsage(&cookie);
        }();
        winrt::check_hresult(result);
    }
}
