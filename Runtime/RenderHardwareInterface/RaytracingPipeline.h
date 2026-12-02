#pragma once
#include <cstdint>
#include <memory>
#include <string_view>
#include <wrl/client.h>
#include "Core/Result.h"

struct ID3D12StateObject;

namespace SDEngine::RenderHardwareInterface
{
    class Buffer;
    class Device;
    class RootSignature;
    struct ShaderBinary;

    // DispatchRays 用の最小の State Object と、そのシェーダテーブル（レイ生成 1 つ、ミス 1 つ、シェーダの無いヒット
    // グループ 1 つ）。ヒットは SER の HitObject で取るので、closest hit を置かない。ルートシグネチャはコンピュートと
    // 同じグローバル bindless のもの。
    class RaytracingPipeline
    {
      public:
        // library は ShaderStage::RayGeneration でコンパイルしたもの。payload_bytes は TraceRay に渡す payload
        // の大きさ。
        [[nodiscard]] static Result<std::unique_ptr<RaytracingPipeline>> Create(
            Device& device, const RootSignature& root, const ShaderBinary& library, std::wstring_view ray_generation,
            std::wstring_view miss, uint32_t payload_bytes);
        ~RaytracingPipeline();
        RaytracingPipeline(const RaytracingPipeline&) = delete;
        RaytracingPipeline& operator=(const RaytracingPipeline&) = delete;

        [[nodiscard]] ID3D12StateObject* Get() const noexcept
        {
            return this->handle.Get();
        }
        // シェーダテーブルの先頭。レイ生成、ミス、ヒットグループの順に RECORD_STRIDE ずつ並ぶ。
        [[nodiscard]] uint64_t GetShaderTableAddress() const noexcept;

        // D3D12_RAYTRACING_SHADER_TABLE_BYTE_ALIGNMENT と同じ（識別子 32 バイトを 64 に揃える）。
        static constexpr uint32_t RECORD_STRIDE = 64;

      private:
        RaytracingPipeline() = default;
        Microsoft::WRL::ComPtr<ID3D12StateObject> handle;
        std::unique_ptr<Buffer> shader_table;
    };
}
