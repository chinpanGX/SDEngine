#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <format>
#include <optional>
#include <string_view>

#include "Core/AllocationCounting.h"
#include "Core/Log.h"
#include "Core/Result.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/PixCapture.h"
#include "Runtime/TestScenes.h"

// テストシーンの描画（Runtime/TestScenes/ の各ファイル）が共有する部品。

namespace SDEngine::TestScenes
{
    namespace Rhi = RenderHardwareInterface;

    // Tests/Runtime.Tests の TriangleTests と同じ大きさ、頂点、色、クリア色。
    constexpr uint32_t TRIANGLE_SIZE = 256;
    constexpr std::array<float, 4> TRIANGLE_CLEAR_COLOR = {0.25f, 0.5f, 0.75f, 1.0f};
    // RenderGraph::TextureDesc の既定のクリア色。
    constexpr std::array<float, 4> DEFAULT_CLEAR_COLOR = {0.0f, 0.0f, 0.0f, 1.0f};
    // 各頂点は位置と RGBA の順。上から下へ増える画素座標をクリップ座標へ変換した値。
    constexpr std::array<float, 24> TRIANGLE_VERTICES = {-0.75f, 0.75f, 0, 1, 1, 0,      0, 1, 0.75f, 0.5f, 0, 1,
                                                         0,      1,     0, 1, 0, -0.75f, 0, 1, 0,     0,    1, 1};

    // フレームの前後で PIX のキャプチャを始めて終える。途中で戻っても、終える。
    class PixFrameScope
    {
      public:
        explicit PixFrameScope(Rhi::PixCapture* target, bool is_target_frame)
            : capture(is_target_frame ? target : nullptr)
        {
            if (this->capture != nullptr)
            {
                this->capture->OnFrameBegin();
            }
        }

        ~PixFrameScope()
        {
            if (this->capture != nullptr)
            {
                this->capture->OnFrameEnd();
            }
        }

        PixFrameScope(const PixFrameScope&) = delete;
        PixFrameScope& operator=(const PixFrameScope&) = delete;

      private:
        Rhi::PixCapture* capture;
    };

    // 数える区間の初めのフレームの始めから、終わりのフレームの終わりまで、ヒープ確保を数える。
    // 途中で戻っても、数えるのをやめる。
    class AllocationCountingFrameScope
    {
      public:
        AllocationCountingFrameScope(bool enabled, uint32_t frame)
            : ends_region(enabled && frame + 1 == ALLOCATION_COUNT_DISCARD_FRAMES + ALLOCATION_COUNTED_FRAMES)
        {
            if (enabled && frame == ALLOCATION_COUNT_DISCARD_FRAMES)
            {
                AllocationCounting::BeginRegion();
            }
        }

        ~AllocationCountingFrameScope()
        {
            if (this->ends_region)
            {
                AllocationCounting::EndRegion();
            }
        }

        AllocationCountingFrameScope(const AllocationCountingFrameScope&) = delete;
        AllocationCountingFrameScope& operator=(const AllocationCountingFrameScope&) = delete;

      private:
        bool ends_region;
    };

    template <typename T> Result<T> Report(Result<T> result, std::string_view what)
    {
        if (!result)
        {
            LogError(std::format("{}: 0x{:08X}", what, static_cast<uint32_t>(result.error())));
        }
        return result;
    }

    // --test-data-dir の差し替え。値が無ければ、既定の場所を探す。
    std::optional<std::filesystem::path>& DataDirectoryOverride();
    // 差し替えがあればそれを、無ければ exe の場所から上へたどって SDEngine.slnx のあるフォルダの Tests/Data
    // を返す。
    std::filesystem::path FindTestDataDirectory();
} // namespace SDEngine::TestScenes
