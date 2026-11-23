#pragma once

#include <cstdint>
#include <memory>

#include "Core/Math.h"
#include "Core/Result.h"
#include "RenderHardwareInterface/DescriptorIndexAllocator.h"

namespace SDEngine::RenderHardwareInterface
{
    class CommandList;
    class ComputePipelineState;
    class DescriptorHeap;
    class Device;
    class RootSignature;
    class ShaderCompiler;
}

namespace SDEngine::RenderPipeline
{
    // RT の影のサンプル 1 つ（RayTracedShadow.hlsl の ShadowSample と同じ並び。32 バイト）。
    struct RayTracedShadowSample
    {
        Float3 position;
        // カメラからの距離（m）。レイの始点のずらし方に使う。
        float distance = 0.0f;
        Float3 normal;
        // 0 なら幾何が無い（空）。出力は 0。
        uint32_t valid = 0;
    };
    static_assert(sizeof(RayTracedShadowSample) == 32);

    // Directional Light へインラインの RayQuery（DXR 1.1）でレイを飛ばし、サンプルごとに光が届くか（1）、
    // 遮られるか（0）を出力のバッファへ書く（FR-GI-01）。Deferred の影（CSM）は置き換えない。
    // 出力を、GBuffer の画素ごとのマスクへ広げるのは、呼ぶ側（FR-GI-01 のテストと、FR-GI-02 以降）。
    class RayTracedShadowPass
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<RayTracedShadowPass>> Create(
            RenderHardwareInterface::Device& device, const RenderHardwareInterface::RootSignature& root,
            RenderHardwareInterface::ShaderCompiler& compiler, const std::filesystem::path& shader_path);

        ~RayTracedShadowPass();
        RayTracedShadowPass(const RayTracedShadowPass&) = delete;
        RayTracedShadowPass& operator=(const RayTracedShadowPass&) = delete;

        // コマンドへ記録する。heap は SetDescriptorHeaps 済みでなくてよい（ここで設定する）。
        // samples_srv は StructuredBuffer<RayTracedShadowSample>、output_uav は RWStructuredBuffer<uint>。
        void Record(RenderHardwareInterface::CommandList& commands, const RenderHardwareInterface::DescriptorHeap& heap,
                    RenderHardwareInterface::DescriptorIndex samples_srv,
                    RenderHardwareInterface::DescriptorIndex output_uav, uint32_t sample_count,
                    RenderHardwareInterface::DescriptorIndex tlas_srv, const Float3& to_light) const;

      private:
        RayTracedShadowPass() = default;

        const RenderHardwareInterface::RootSignature* root = nullptr;
        std::unique_ptr<RenderHardwareInterface::ComputePipelineState> pipeline;
    };
}
