#pragma once

#include "core/Result.h"
#include "engine/compiler/PresetDef.h"
#include "layout/AutoLayout.h"

#include <Windows.h>
#include <winrt/base.h>

#include <atomic>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>

namespace shaderlayer
{
    // How to place the image: measured, given, or the whole window if both are empty.
    struct LayoutChoice
    {
        std::shared_ptr<const AutoLayoutOptions> automatic;
        std::optional<ShaderLayout> manual;
    };

    // Captures the window of a game and draws it with a preset. One thread does everything that
    // touches Direct3D and the output window. The functions can be called from any other thread.
    class Session
    {
    public:
        explicit Session(HWND game);
        ~Session(); // stops

        Session(const Session&) = delete;
        Session& operator=(const Session&) = delete;

        // Waits until the capture is started. Call it once.
        Result Start();

        // Waits until the first image is displayed, or ready if the layout is not measured yet. Not from two threads at once.
        Result Show(std::unique_ptr<PresetDef> preset);

        void SetLayout(const LayoutChoice& layout);

        // Layout of the displayed image. Nothing if none is displayed yet.
        std::optional<ShaderLayout> UsedLayout();

        // The reason of the end if the session ended by itself.
        Result Status(float& fps);

        void Stop();

    private:
        struct Request
        {
            std::unique_ptr<PresetDef> preset;
            std::promise<Result> answer;
        };

        void Run() noexcept;

        const HWND m_game;
        std::thread m_thread;
        std::promise<Result> m_started;
        std::atomic<bool> m_stop = false;
        std::atomic<float> m_fps = 0;
        winrt::handle m_wake;

        std::mutex m_mutex; // protects every member below
        LayoutChoice m_layout;
        int m_layoutRevision = 0; // counts the changes
        std::optional<ShaderLayout> m_usedLayout;
        std::unique_ptr<Request> m_request;
        bool m_ended = false;
        Result m_end;
    };
}
