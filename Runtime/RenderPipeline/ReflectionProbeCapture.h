#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <vector>

#include "Core/Result.h"
#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "RenderPipeline/ReflectionProbeData.h"

namespace SDEngine::RenderPipeline
{
    // 同時に使う Reflection Probe の最大数（Hierarchy の先頭から）。
    inline constexpr uint32_t MAX_REFLECTION_PROBES = 4;

    // Reflection Probe のキャプチャ（FR-RND-05）。置いたとき、動かしたとき、環境を作り直したときに、プローブごとに
    // 6 面のキューブを作って鏡面プリフィルタを掛ける。ベイクはしない。
    // shortcut: キャプチャは大気の Sky-View だけを引く（位置に依らない）。シーンのジオメトリは、6 面のカメラで
    // パスを回せるようになったときに描き足す。
    //
    // プローブの GPU データ（float4 の並び。EnvironmentIbl.hlsli の SampleIblSpecularProbes が読む）:
    // [0] = uint の数、プローブのプリフィルタの UAV の番号。プローブ i は [1+3i] = 箱の中心と Box Projection
    // の有無（w）、 [2+3i] = 箱の大きさ、[3+3i] = キャプチャの位置。プローブ i のプリフィルタは、i * PrefilterTexels()
    // 画素目から。
    class ReflectionProbeCapture
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<ReflectionProbeCapture>> Create(
            RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap,
            const RenderHardwareInterface::RootSignature& root, RenderHardwareInterface::ShaderCompiler& compiler,
            const std::filesystem::path& shader_directory);
        ~ReflectionProbeCapture();
        ReflectionProbeCapture(const ReflectionProbeCapture&) = delete;
        ReflectionProbeCapture& operator=(const ReflectionProbeCapture&) = delete;

        // プローブのデータを書く。毎フレーム呼ぶ（Upload のバッファへの書き込みだけ）。先頭 MAX_REFLECTION_PROBES
        // 個を使う。
        void Update(std::span<const ReflectionProbeData> probes);

        // 位置が変わったプローブがあるか、environment_rebuilt のときだけ、キャプチャを積む。Environment のパスの中で、
        // AtmosphereLuts::Record のあとに呼ぶ。
        void Record(RenderHardwareInterface::CommandList& commands, const RenderHardwareInterface::RootSignature& root,
                    std::span<const ReflectionProbeData> probes, bool environment_rebuilt, uint32_t params_srv,
                    uint32_t sky_view_uav);

        [[nodiscard]] uint32_t GetProbeSrvIndex() const noexcept
        {
            return this->probe_buffer->GetSrvIndex();
        }

      private:
        ReflectionProbeCapture();

        std::unique_ptr<RenderHardwareInterface::Buffer> probe_buffer;
        std::unique_ptr<RenderHardwareInterface::Buffer> cube;
        std::unique_ptr<RenderHardwareInterface::Buffer> prefilter;
        std::unique_ptr<RenderHardwareInterface::ComputePipelineState> cube_pipeline;
        std::unique_ptr<RenderHardwareInterface::ComputePipelineState> prefilter_pipeline;
        std::vector<Float3> captured_positions;
        bool transitioned = false;
        bool warned_overflow = false;
    };
}
