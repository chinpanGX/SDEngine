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
    // Local Volume のギズモ（FR-SV-07。Editor Overlay の一部）。有効な Local の Volume の形状（Box、Sphere）を実線、
    // ブレンド距離の範囲を破線で描く。選んだ Volume は不透明度を上げ、形状の面を薄く塗る。Box の範囲は、各面を
    // Blend Distance だけ外へ出した箱、Sphere の範囲は半径に Blend Distance を足した球で近似する。シーンの深度で
    // テストし（深度には書かない）、頂点はシェーダが SV_VertexID から作る（ヒープを確保しない。NFR-11）。
    // 呼ぶのは、コマンドを記録するスレッド 1 本だけ。device、heap、frames より先に壊す。
    class VolumeGizmoRenderer
    {
      public:
        // 線の太さ（画素）。
        static constexpr float LINE_WIDTH = 1.5f;

        [[nodiscard]] static Result<std::unique_ptr<VolumeGizmoRenderer>> Create(
            RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap,
            RenderHardwareInterface::FrameResources& frames, RenderHardwareInterface::Format color_format);

        ~VolumeGizmoRenderer();
        VolumeGizmoRenderer(const VolumeGizmoRenderer&) = delete;
        VolumeGizmoRenderer& operator=(const VolumeGizmoRenderer&) = delete;

        // 今のフレームのコマンドリストに記録する。カメラが無いときは何もしない。depth は、シーンを描いた深度
        // （target と同じ大きさ）。
        void Render(const RenderScene& scene, RenderHardwareInterface::Texture& target,
                    RenderHardwareInterface::Texture& depth);

      private:
        VolumeGizmoRenderer(RenderHardwareInterface::DescriptorHeap& heap,
                            RenderHardwareInterface::FrameResources& frames,
                            RenderHardwareInterface::Format color_format);

        RenderHardwareInterface::DescriptorHeap& heap;
        RenderHardwareInterface::FrameResources& frames;
        RenderHardwareInterface::Format color_format;
        std::unique_ptr<RenderHardwareInterface::RootSignature> root;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> line_pipeline;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> fill_pipeline;
    };
}
