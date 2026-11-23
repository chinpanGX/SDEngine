#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "RenderGraph/RenderGraphResources.h"
#include "RenderHardwareInterface/DescriptorIndexAllocator.h"
#include "RenderPipeline/GBuffer.h"

namespace SDEngine::RenderHardwareInterface
{
    class DescriptorHeap;
    class GraphicsPipelineState;
    class RootSignature;
}

namespace SDEngine::RenderPipeline
{
    // 描く 1 回分（プリミティブ 1 つ）。物体の定数は、アップロードのリングの object_offset にある。
    struct DeferredDrawItem
    {
        RenderHardwareInterface::DescriptorIndex vertex_index = 0;
        RenderHardwareInterface::DescriptorIndex index_index = 0;
        uint32_t index_count = 0;
        uint32_t object_offset = 0;
        bool double_sided = false;
    };

    // DeferredRenderer が持ち、パスの execute が、ポインタで読む（execute のキャプチャを PassFunction
    // の上限に収めるため。 FR-RG-01）。Render ごとに、draws とリングの場所を書き換える。
    struct DeferredPassData
    {
        RenderHardwareInterface::DescriptorHeap* heap = nullptr;
        std::unique_ptr<RenderHardwareInterface::RootSignature> root;
        // 添字は double_sided。
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> prepass[2];
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> gbuffer[2];
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> lighting;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> tonemap;
        // デバッグ表示（FR-SV-08）。debug_view_pso は debug_view の描画先（DEBUG_VIEW_FORMAT）へ、debug_present
        // は出力へ書く。
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> debug_view_pso;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> debug_present;
        // 出力を 1 色で塗る（Wireframe の背景）。
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> background_fill;
        // 三角形の辺を描く（出力へ。深度は使わず、裏面も描く）。
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> wireframe;

        std::vector<DeferredDrawItem> draws;
        RenderHardwareInterface::DescriptorIndex ring_index = 0;
        uint32_t frame_offset = 0;
        uint32_t width = 0;
        uint32_t height = 0;
        // 出力が sRGB の形式でないとき、Tonemap のパスが sRGB の符号化をする。
        bool encode_srgb = false;
        // Tonemap のパスが Scene Color に掛ける露出係数（Render ごとにカメラの絞り・シャッター速度・ISO から求める）。
        float exposure = 1.0f;

        // GBuffer のパスの setup が作り、Deferred Lighting のパスが読む。
        GBufferTargets targets;
        RenderGraph::TextureHandle scene_color;
        // デバッグ表示のパスが作る、線形の値の描画先（DebugViewMode が None のときは無効）。
        RenderGraph::TextureHandle debug_view;
    };
}
