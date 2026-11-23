#pragma once

#include <memory>

#include "Core/Result.h"
#include "RenderHardwareInterface/Format.h"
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
    // グリッド（FR-SV-02。Editor Overlay の一部）。Unity と同じく、y = 0 の XZ 平面に 1 m 間隔で線を引き（10 m ごとに
    // 濃い線）、カメラから遠いほど薄くする。シーンの深度でテストするので、物の手前には描かない（深度には書かない）。
    // 呼ぶのは、コマンドを記録するスレッド 1 本だけ。device、heap、frames より先に壊す。
    class GridRenderer
    {
      public:
        // この距離（m）で線が見えなくなる。
        static constexpr float FADE_DISTANCE = 100.0f;

        [[nodiscard]] static Result<std::unique_ptr<GridRenderer>> Create(
            RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap,
            RenderHardwareInterface::FrameResources& frames, RenderHardwareInterface::Format color_format);

        ~GridRenderer();
        GridRenderer(const GridRenderer&) = delete;
        GridRenderer& operator=(const GridRenderer&) = delete;

        // 今のフレームのコマンドリストに記録する。カメラが無いときは何もしない。depth は、シーンを描いた深度
        // （target と同じ大きさ）。
        void Render(const RenderScene& scene, RenderHardwareInterface::Texture& target,
                    RenderHardwareInterface::Texture& depth);

      private:
        GridRenderer(RenderHardwareInterface::DescriptorHeap& heap, RenderHardwareInterface::FrameResources& frames,
                     RenderHardwareInterface::Format color_format);

        RenderHardwareInterface::DescriptorHeap& heap;
        RenderHardwareInterface::FrameResources& frames;
        RenderHardwareInterface::Format color_format;
        std::unique_ptr<RenderHardwareInterface::RootSignature> root;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> pipeline;
    };
}
