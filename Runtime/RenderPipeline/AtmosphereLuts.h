#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>

#include "Core/Result.h"
#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/ShaderCompiler.h"

namespace SDEngine::RenderPipeline
{
    // 大気散乱の LUT の大きさ（Hillaire 2020 の既定。AtmosphereCommon.hlsli の定数と同じにする。FR-RND-05）。
    struct AtmosphereLutSizes
    {
        static constexpr uint32_t TRANSMITTANCE_W = 256;
        static constexpr uint32_t TRANSMITTANCE_H = 64;
        static constexpr uint32_t MULTI_SCATTERING = 32;
        static constexpr uint32_t SKY_VIEW_W = 384;
        static constexpr uint32_t SKY_VIEW_H = 216;
    };

    // Transmittance、Multi-scattering、Sky-View の 3 つの LUT（float4 のバッファ。UAV のまま読み書きする）。
    // パラメータ（StructuredBuffer<float4> 8 個。PackAtmosphereParameters）が変わったときだけ Record する。
    class AtmosphereLuts
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<AtmosphereLuts>> Create(
            RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap,
            const RenderHardwareInterface::RootSignature& root, RenderHardwareInterface::ShaderCompiler& compiler,
            const std::filesystem::path& shader_directory);
        ~AtmosphereLuts();
        AtmosphereLuts(const AtmosphereLuts&) = delete;
        AtmosphereLuts& operator=(const AtmosphereLuts&) = delete;

        // 3 つの Dispatch を積む。SetDescriptorHeaps は呼び出し側が済ませておく。params_srv は 8 個の float4 の SRV の番号。
        void Record(RenderHardwareInterface::CommandList& commands, const RenderHardwareInterface::RootSignature& root,
                    uint32_t params_srv);

        [[nodiscard]] RenderHardwareInterface::Buffer& GetSkyView() noexcept
        {
            return *this->sky_view;
        }
        [[nodiscard]] RenderHardwareInterface::Buffer& GetTransmittance() noexcept
        {
            return *this->transmittance;
        }
        [[nodiscard]] RenderHardwareInterface::Buffer& GetMultiScattering() noexcept
        {
            return *this->multi_scattering;
        }

      private:
        AtmosphereLuts();

        std::unique_ptr<RenderHardwareInterface::Buffer> transmittance;
        std::unique_ptr<RenderHardwareInterface::Buffer> multi_scattering;
        std::unique_ptr<RenderHardwareInterface::Buffer> sky_view;
        std::unique_ptr<RenderHardwareInterface::ComputePipelineState> transmittance_pipeline;
        std::unique_ptr<RenderHardwareInterface::ComputePipelineState> multi_scattering_pipeline;
        std::unique_ptr<RenderHardwareInterface::ComputePipelineState> sky_view_pipeline;
        RenderHardwareInterface::ResourceState state = RenderHardwareInterface::ResourceState::Common;
    };
}
