#pragma once

namespace shaderlayer
{
    // Gives COM to every thread that did not initialize it. Once for the process, because C++/WinRT
    // keeps objects from one session to the next. Throws on failure.
    void UseComForever();
}
