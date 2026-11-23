#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "Core/Result.h"
#include "RenderHardwareInterface/DescriptorIndexAllocator.h"
#include "RenderHardwareInterface/Format.h"
#include "RenderPipeline/ModelUploader.h"
#include "RenderPipeline/RenderScene.h"

namespace SDEngine::RenderHardwareInterface
{
    class DescriptorHeap;
    class Device;
    class FrameResources;
    class GraphicsPipelineState;
    class RootSignature;
    class Texture;
}

namespace SDEngine::RenderPipeline
{
    class EditorMeshRenderer;

    // 選択アウトライン（FR-SV-02。Editor Overlay
    // の一部）。選んだエンティティ（RenderMeshItem::selected）のメッシュだけを 描いたマスクから、輪郭の外側 1 画素（8
    // 近傍。斜めも含む）を、EditorOverlayColors の SELECTION_OUTLINE_COLOR で塗る。
    // マスクは深度を見ない（ほかの物に隠れた部分も塗る）ので、輪郭は隠れていても見える。
    // 呼ぶのは、コマンドを記録するスレッド 1 本だけ。device、heap、frames より先に壊す。
    class SelectionOutlinePass
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<SelectionOutlinePass>> Create(
            RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap,
            RenderHardwareInterface::FrameResources& frames, RenderHardwareInterface::Format color_format);

        ~SelectionOutlinePass();
        SelectionOutlinePass(const SelectionOutlinePass&) = delete;
        SelectionOutlinePass& operator=(const SelectionOutlinePass&) = delete;

        // マスクを target と同じ大きさにそろえ、mesh_renderer でマスクを塗り、輪郭を target に塗る。選んだメッシュも
        // カメラも無いときは何もしない（false）。何かを塗ったら true。
        bool Render(const RenderScene& scene, std::span<const GpuModel> models, EditorMeshRenderer& mesh_renderer,
                    RenderHardwareInterface::Texture& target);

        // 直近の Render が使ったマスク（Rgba8Unorm。選んだメッシュの画素が RGBA すべて 1）。まだ作っていないときは
        // null。 テストが、輪郭の位置を CPU で求めるために読む。
        [[nodiscard]] RenderHardwareInterface::Texture* GetMask() const noexcept
        {
            return this->mask.get();
        }

      private:
        struct PendingMask
        {
            std::unique_ptr<RenderHardwareInterface::Texture> texture;
            RenderHardwareInterface::DescriptorIndex srv_index = 0;
            uint64_t fence_value = 0;
        };

        SelectionOutlinePass(RenderHardwareInterface::DescriptorHeap& heap,
                             RenderHardwareInterface::FrameResources& frames, RenderHardwareInterface::Device& device,
                             RenderHardwareInterface::Format color_format);

        // GPU が使い終えた古いマスクを解放する。
        void Collect();
        // マスクを width x height にする。作れなければ false。
        [[nodiscard]] bool EnsureMask(uint32_t width, uint32_t height);

        RenderHardwareInterface::DescriptorHeap& heap;
        RenderHardwareInterface::FrameResources& frames;
        RenderHardwareInterface::Device& device;
        RenderHardwareInterface::Format color_format;
        std::unique_ptr<RenderHardwareInterface::RootSignature> root;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> pipeline;
        std::unique_ptr<RenderHardwareInterface::Texture> mask;
        std::vector<PendingMask> pending_masks;
    };
}
