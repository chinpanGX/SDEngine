#pragma once

#include <array>
#include <cstdint>

#include "RenderGraph/RenderGraphBuilder.h"
#include "RenderGraph/RenderGraphResources.h"
#include "RenderHardwareInterface/Format.h"

namespace SDEngine::RenderPipeline
{
    // GBuffer と、遅延シェーディングのほかの描画先の形式。色の描画先で sRGB なのは GBuffer0 だけ。
    inline constexpr RenderHardwareInterface::Format GBUFFER0_FORMAT = RenderHardwareInterface::Format::Rgba8UnormSrgb;
    inline constexpr RenderHardwareInterface::Format GBUFFER1_FORMAT = RenderHardwareInterface::Format::Rgba8Unorm;
    inline constexpr RenderHardwareInterface::Format GBUFFER2_FORMAT = RenderHardwareInterface::Format::Rgba8Unorm;
    inline constexpr RenderHardwareInterface::Format GBUFFER3_FORMAT = RenderHardwareInterface::Format::Rgba16Float;
    inline constexpr RenderHardwareInterface::Format MOTION_VECTORS_FORMAT = RenderHardwareInterface::Format::Rg16Float;
    inline constexpr RenderHardwareInterface::Format SCENE_COLOR_FORMAT = RenderHardwareInterface::Format::Rgba16Float;
    // デバッグ表示の描画先（線形の値のまま書く）。
    inline constexpr RenderHardwareInterface::Format DEBUG_VIEW_FORMAT = RenderHardwareInterface::Format::Rgba16Float;
    inline constexpr RenderHardwareInterface::Format DEPTH_FORMAT = RenderHardwareInterface::Format::D32FloatS8X24Uint;

    // GBuffer のパスが書くリソース。Depth は、呼び出し側が持つ深度のテクスチャを取り込んだもの（深度は Render Graph
    // の一時リソースにできない: 画面を超えて Editor Overlay などが使う）。
    struct GBufferTargets
    {
        // 0: Albedo / Material Flags、1: Metallic / Occlusion、2: Normal / Smoothness、3: Emission。
        std::array<RenderGraph::TextureHandle, 4> gbuffer;
        RenderGraph::TextureHandle motion_vectors;
        RenderGraph::TextureHandle depth;
    };

    // GBuffer0〜3 と Motion Vectors を、一時リソースとして作る（GBuffer のパスの setup から呼ぶ）。クリア色はすべて 0。
    // depth は、そのまま GBufferTargets に入れる。
    [[nodiscard]] GBufferTargets CreateGBufferTargets(RenderGraph::RenderGraphBuilder& builder, uint32_t width,
                                                      uint32_t height, RenderGraph::TextureHandle depth);
}
