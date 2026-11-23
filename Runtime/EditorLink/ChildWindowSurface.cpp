#include "pch.h"

#include "EditorLink/ChildWindowSurface.h"

#include <ole2.h>

#include <sstream>

#include "Core/Log.h"
#include "Core/Thread.h"
#include "Core/Window.h"
#include "EditorLink/ViewDropTarget.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/SwapChain.h"

namespace SDEngine::EditorLink
{
    namespace
    {
        // ウィンドウスレッドが作った結果を、Attach に渡す。
        struct WindowThreadState
        {
            std::mutex mutex;
            std::condition_variable ready_signal;
            bool ready = false;
            HRESULT result = S_OK;
            HWND__* handle = nullptr;
        };

        void PublishResult(WindowThreadState& state, HRESULT result, HWND__* handle)
        {
            {
                const std::lock_guard lock(state.mutex);
                state.ready = true;
                state.result = result;
                state.handle = handle;
            }
            state.ready_signal.notify_one();
        }

        // テスト用の入口（環境変数 SDENGINE_TEST_INPUT_HOOK が設定されているときだけ）。「drop <guid> <x> <y>」を、OLE
        // のドロップを受けたのと同じ on_drop に渡す。実際のドラッグ（カーソルを奪う）を使わずに、別プロセスのテストが
        // DropOnView を起こすため。
        bool IsTestInputHookEnabled()
        {
            char value[8] = {};
            return GetEnvironmentVariableA("SDENGINE_TEST_INPUT_HOOK", value, sizeof(value)) > 0;
        }

        void HandleTestInput(std::string_view payload, const ViewSurfaceEvents& events)
        {
            std::istringstream stream{std::string(payload)};
            std::string command;
            std::string guid;
            int32_t x = 0;
            int32_t y = 0;
            if ((stream >> command >> guid >> x >> y) && command == "drop" && events.on_drop)
            {
                events.on_drop(guid, x, y);
            }
        }

        void RunWindowThread(const std::stop_token& stop_token, WindowThreadState& state, uint64_t parent_handle,
                             uint32_t width, uint32_t height, const ViewSurfaceEvents& events)
        {
            // OLE のドロップ先は、STA のスレッドでないと登録できない。
            const bool ole_initialized = SUCCEEDED(OleInitialize(nullptr));
            {
                auto window = Window::CreateChild(parent_handle, width, height);
                if (!window)
                {
                    PublishResult(state, window.error(), nullptr);
                }
                else
                {
                    ChildWindowEvents child_events{.on_focus = events.on_focus, .on_shortcut = events.on_shortcut};
                    if (IsTestInputHookEnabled())
                    {
                        child_events.on_test_input = [&events](std::string_view payload) {
                            HandleTestInput(payload, events);
                        };
                    }
                    (*window)->SetChildEvents(std::move(child_events));
                    // ウィンドウより先に解除するため、ウィンドウより後に宣言する。
                    std::unique_ptr<ViewDropTarget> drop_target;
                    if (auto registered = ViewDropTarget::Register((*window)->GetHandle(), events.on_drop))
                    {
                        drop_target = std::move(*registered);
                    }
                    else
                    {
                        LogWarning(std::format("[EditorLink] ドロップ先を登録できない: 0x{:08X}",
                                               static_cast<uint32_t>(registered.error())));
                    }
                    PublishResult(state, S_OK, (*window)->GetHandle());
                    while (!stop_token.stop_requested() && (*window)->WaitAndPump(20))
                    {
                    }
                }
            }
            if (ole_initialized)
            {
                OleUninitialize();
            }
        }
    }

    ChildWindowSurface::ChildWindowSurface(RenderHardwareInterface::Device& device,
                                           RenderHardwareInterface::SwapChain& fallback)
        : device(device), fallback(fallback)
    {
    }

    ChildWindowSurface::~ChildWindowSurface()
    {
        this->Detach();
    }

    void ChildWindowSurface::SetEvents(ViewSurfaceEvents value)
    {
        this->events = std::move(value);
    }

    Result<void> ChildWindowSurface::Attach(uint64_t parent_value, uint32_t width, uint32_t height)
    {
        this->Detach();
        auto state = std::make_shared<WindowThreadState>();
        this->window_thread = StartThread(
            "ViewWindow", [state, parent_value, width, height, events = this->events](std::stop_token stop_token) {
                RunWindowThread(stop_token, *state, parent_value, width, height, events);
            });
        {
            std::unique_lock lock(state->mutex);
            state->ready_signal.wait(lock, [&state] { return state->ready; });
        }
        if (FAILED(state->result))
        {
            this->window_thread = {};
            return std::unexpected(state->result);
        }
        this->child_handle = state->handle;
        this->parent_handle = reinterpret_cast<HWND__*>(static_cast<uintptr_t>(parent_value));

        auto created = RenderHardwareInterface::SwapChain::Create(this->device, this->child_handle, width, height);
        if (!created)
        {
            this->Detach();
            return std::unexpected(created.error());
        }
        this->swap_chain = std::move(*created);
        return {};
    }

    void ChildWindowSurface::Detach()
    {
        if (this->swap_chain)
        {
            // GPU がバックバッファを使い終えてから、スワップチェーンを放す。ウィンドウは、そのあとで壊す。
            if (const auto idle = this->device.WaitForIdle(); !idle)
            {
                LogError(std::format("[EditorLink] 切り離しの前の GPU の待ちに失敗した: 0x{:08X}",
                                     static_cast<uint32_t>(idle.error())));
            }
            this->swap_chain.reset();
        }
        if (this->window_thread.joinable())
        {
            this->window_thread.request_stop();
            this->window_thread.join();
        }
        this->child_handle = nullptr;
        this->parent_handle = nullptr;
    }

    Result<void> ChildWindowSurface::Resize(uint32_t width, uint32_t height)
    {
        Check(this->swap_chain != nullptr, "つながっていない描画先の大きさを変えようとした");
        Window::SetChildClientSize(this->child_handle, width, height);
        return this->swap_chain->Resize(width, height);
    }

    bool ChildWindowSurface::IsAttached() const
    {
        return this->swap_chain != nullptr;
    }

    bool ChildWindowSurface::IsParentAlive() const
    {
        return this->swap_chain != nullptr && IsWindow(this->parent_handle) && IsWindow(this->child_handle);
    }

    uint32_t ChildWindowSurface::GetWidth() const
    {
        return this->swap_chain ? this->swap_chain->GetWidth() : 0;
    }

    uint32_t ChildWindowSurface::GetHeight() const
    {
        return this->swap_chain ? this->swap_chain->GetHeight() : 0;
    }

    RenderHardwareInterface::SwapChain& ChildWindowSurface::GetActiveSwapChain() noexcept
    {
        return this->swap_chain ? *this->swap_chain : this->fallback;
    }
}
