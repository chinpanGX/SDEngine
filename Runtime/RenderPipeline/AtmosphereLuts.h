#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>

#include "Core/Result.h"
#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/ShaderCompiler.h"
#include "../Shaders/EnvironmentSettings.hlsli"

namespace SDEngine::RenderPipeline
{
    // 大気散乱の LUT の大きさ（Hillaire 2020 の既定。AtmosphereCommon.hlsli の定数と同じにする）。
    struct AtmosphereLutSizes
    {
        static constexpr uint32_t TRANSMITTANCE_W = 256;
        static constexpr uint32_t TRANSMITTANCE_H = 64;
        static constexpr uint32_t MULTI_SCATTERING = 32;
        static constexpr uint32_t SKY_VIEW_W = 384;
        static constexpr uint32_t SKY_VIEW_H = 216;
    };

    // 環境光の LUT の 1 画素のバイト数。キューブとプリフィルタは R16G16B16A16_FLOAT、DFG は R16G16_FLOAT（計画
    // 決めたこと 6）。 並びは Shaders/EnvironmentIbl.hlsli の PackHalf4 / PackHalf2（バッファに half を詰めて持つ）。
    inline constexpr uint32_t HALF4_STRIDE = 8;
    inline constexpr uint32_t HALF2_STRIDE = 4;

    // 環境光の LUT の大きさ。値は Shaders/EnvironmentSettings.hlsli の 1 か所（シェーダと共有）。
    struct EnvironmentSizes
    {
        static constexpr uint32_t CUBE = ENV_CUBE_SIZE;
        static constexpr uint32_t PREFILTER_MIPS = ENV_PREFILTER_MIPS;
        static constexpr uint32_t DFG = DFG_SIZE;
        static constexpr uint32_t CUBE_TEXELS = 6 * CUBE * CUBE;
        // 全 mip の画素数（mip ごとに 6 面 × s × s、s = max(CUBE >> mip, 1)）。
        static constexpr uint32_t PrefilterTexels() noexcept
        {
            uint32_t total = 0;
            for (uint32_t i = 0; i < PREFILTER_MIPS; ++i)
            {
                const uint32_t s = (CUBE >> i) > 1 ? (CUBE >> i) : 1;
                total += 6 * s * s;
            }
            return total;
        }
    };

    // Transmittance、Multi-scattering、Sky-View の 3 つの LUT と、そこから作る環境光（キューブ、SH9、GGX
    // プリフィルタ、DFG）（キューブ、プリフィルタ、DFG は half 詰めのバッファ。ほかは float4。UAV
    // のまま読み書きする）。 パラメータ（StructuredBuffer<float4> 8 個。PackAtmosphereParameters）が変わったときだけ
    // Record する。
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

        // 3 つの大気 LUT（Transmittance、Multi-Scattering、Sky-View）を作る Dispatch を積む。SetDescriptorHeaps
        // は呼び出し側が 済ませておく。params_srv は 8 個の float4 の SRV の番号。
        void RecordLuts(RenderHardwareInterface::CommandList& commands,
                        const RenderHardwareInterface::RootSignature& root, uint32_t params_srv);

        // 環境キューブの faces の面を Sky-View から作り、swap のときは続けて SH9
        // とプリフィルタを作り直す。 DFG は最初の 1 回だけ。RecordLuts のあとに呼ぶ。faces が空で swap
        // でなければ何もしない。
        void RecordCube(RenderHardwareInterface::CommandList& commands,
                        const RenderHardwareInterface::RootSignature& root, uint32_t params_srv,
                        std::span<const uint32_t> faces, bool swap);

        // 全部の LUT と環境光のバッファ。Render Graph に取り込むときに使う。Record のあとは、どれも UAV の状態。
        [[nodiscard]] std::array<RenderHardwareInterface::Buffer*, 7> GetBuffers() noexcept
        {
            return {this->transmittance.get(), this->multi_scattering.get(), this->sky_view.get(), this->env_cube.get(),
                    this->sh9.get(),           this->prefilter.get(),        this->dfg.get()};
        }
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
        [[nodiscard]] RenderHardwareInterface::Buffer& GetSh9() noexcept
        {
            return *this->sh9;
        }
        [[nodiscard]] RenderHardwareInterface::Buffer& GetPrefilter() noexcept
        {
            return *this->prefilter;
        }
        [[nodiscard]] RenderHardwareInterface::Buffer& GetDfg() noexcept
        {
            return *this->dfg;
        }

      private:
        AtmosphereLuts();

        std::unique_ptr<RenderHardwareInterface::Buffer> transmittance;
        std::unique_ptr<RenderHardwareInterface::Buffer> multi_scattering;
        std::unique_ptr<RenderHardwareInterface::Buffer> sky_view;
        std::unique_ptr<RenderHardwareInterface::Buffer> env_cube;
        std::unique_ptr<RenderHardwareInterface::Buffer> sh9;
        std::unique_ptr<RenderHardwareInterface::Buffer> prefilter;
        std::unique_ptr<RenderHardwareInterface::Buffer> dfg;
        std::unique_ptr<RenderHardwareInterface::ComputePipelineState> transmittance_pipeline;
        std::unique_ptr<RenderHardwareInterface::ComputePipelineState> multi_scattering_pipeline;
        std::unique_ptr<RenderHardwareInterface::ComputePipelineState> sky_view_pipeline;
        std::unique_ptr<RenderHardwareInterface::ComputePipelineState> cube_pipeline;
        std::unique_ptr<RenderHardwareInterface::ComputePipelineState> sh9_pipeline;
        std::unique_ptr<RenderHardwareInterface::ComputePipelineState> prefilter_pipeline;
        std::unique_ptr<RenderHardwareInterface::ComputePipelineState> dfg_pipeline;
        void TransitionToUav(RenderHardwareInterface::CommandList& commands);

        bool dfg_built = false;
        RenderHardwareInterface::ResourceState state = RenderHardwareInterface::ResourceState::Common;
    };
}
