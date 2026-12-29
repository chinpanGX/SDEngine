#pragma once

#include <cstdint>
#include <memory>
#include <thread>

#include "Core/Result.h"
#include "EditorLink/ViewHost.h"

struct HWND__;

namespace SDEngine::RenderHardwareInterface
{
    class Device;
    class SwapChain;
}

namespace SDEngine::EditorLink
{
    // エディタの入れ物（別プロセスの親）の子ウィンドウと、そのスワップチェーン。
    // 子ウィンドウは専用のウィンドウスレッドで作って回し、スワップチェーンはメインスレッドが持つ。
    // 親のメッセージの処理が止まっても、メインスレッドが道連れにならないため。
    class ChildWindowSurface final : public IViewSurface
    {
      public:
        // fallback は、つながっていないあいだに描く先（最上位の窓のスワップチェーン）。呼ぶ側が持ち続ける。
        ChildWindowSurface(RenderHardwareInterface::Device& device, RenderHardwareInterface::SwapChain& fallback);
        ~ChildWindowSurface() override;

        Result<void> Attach(uint64_t parent_handle, uint32_t width, uint32_t height) override;
        void Detach() override;
        Result<void> Resize(uint32_t width, uint32_t height) override;
        [[nodiscard]] bool IsAttached() const override;
        [[nodiscard]] bool IsParentAlive() const override;
        [[nodiscard]] uint32_t GetWidth() const override;
        [[nodiscard]] uint32_t GetHeight() const override;
        void SetEvents(ViewSurfaceEvents events) override;

        // 今のフレームで描くスワップチェーン。つながっていれば子ウィンドウのもの、そうでなければ fallback。
        [[nodiscard]] RenderHardwareInterface::SwapChain& GetActiveSwapChain() noexcept;

        // 子ウィンドウ。つながっていなければ nullptr。付け直すと、別の値になる。
        [[nodiscard]] HWND__* GetWindowHandle() const noexcept;

      private:
        RenderHardwareInterface::Device& device;
        RenderHardwareInterface::SwapChain& fallback;
        ViewSurfaceEvents events;
        std::unique_ptr<RenderHardwareInterface::SwapChain> swap_chain;
        // ウィンドウを持つのは、ウィンドウスレッド。ここからは、大きさを投げるのと、生きているかを見るのだけに使う。
        HWND__* child_handle = nullptr;
        HWND__* parent_handle = nullptr;
        // swap_chain より後に壊れるよう、最後に置く（ウィンドウは、スワップチェーンより後に壊す）。
        std::jthread window_thread;
    };
}
