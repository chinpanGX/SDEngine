#pragma once

#include <algorithm>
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
#include "RenderPipeline/AtmosphereLuts.h"

namespace SDEngine::RenderPipeline
{
    // 空気遠近の 3D LUT の大きさと範囲（Hillaire 2020 の既定。FR-TOD-04）。
    // Shaders/AerialPerspectiveCommon.hlsli の定数と同じにする。
    struct AerialPerspectiveSettings
    {
        static constexpr uint32_t SIZE = 32;            // 画面の縦と横の分割
        static constexpr uint32_t SLICE_COUNT = 32;     // 奥行きの枚数
        static constexpr float MAX_DISTANCE_KM = 32.0f; // 枚 k は、カメラから (k + 1) km まで積分した値
        // 透明のシェーダへ渡す「LUT が無い（掛けない）」の番号。AERIAL_PERSPECTIVE_NONE と同じ。
        static constexpr uint32_t NO_LUT = 0xFFFFFFFFu;
    };

    // 距離（km）から、LUT の枚の位置（小数）を求める。-1 がカメラの位置（散乱光 0、透過率 1）、SLICE_COUNT - 1
    // が最後の 1 枚。範囲の外は最後の 1 枚の値になる。シェーダの SampleAerialPerspective と同じ式。
    [[nodiscard]] constexpr float AerialPerspectiveSliceFromDistance(float distance_km) noexcept
    {
        const float count = static_cast<float>(AerialPerspectiveSettings::SLICE_COUNT);
        return std::clamp(distance_km * count / AerialPerspectiveSettings::MAX_DISTANCE_KM, 0.0f, count) - 1.0f;
    }

    // カメラ空間の 3D LUT（32 x 32 x 32 の float4。RGB が散乱光、A が平均の透過率）。UAV のまま読み書きする。
    // 添字は (枚 * SIZE + y) * SIZE + x。カメラか大気が変わるので、毎フレーム Record する。
    class AerialPerspectiveLut
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<AerialPerspectiveLut>> Create(
            RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap,
            const RenderHardwareInterface::RootSignature& root, RenderHardwareInterface::ShaderCompiler& compiler,
            const std::filesystem::path& shader_directory);
        ~AerialPerspectiveLut();
        AerialPerspectiveLut(const AerialPerspectiveLut&) = delete;
        AerialPerspectiveLut& operator=(const AerialPerspectiveLut&) = delete;

        // LUT を作る Dispatch を積む。SetDescriptorHeaps は呼び出し側が済ませておく。atmosphere の RecordLuts
        // のあとに呼ぶ。frame_ring_srv と frame_ring_offset は、フレームの定数（FrameConstants）のバッファの SRV
        // の番号とバイトの位置。params_srv は大気のパラメータ（8 個の float4）の SRV の番号。
        void Record(RenderHardwareInterface::CommandList& commands, const RenderHardwareInterface::RootSignature& root,
                    uint32_t frame_ring_srv, uint32_t frame_ring_offset, uint32_t params_srv,
                    AtmosphereLuts& atmosphere);

        [[nodiscard]] RenderHardwareInterface::Buffer& GetLut() noexcept
        {
            return *this->lut;
        }

      private:
        AerialPerspectiveLut();

        std::unique_ptr<RenderHardwareInterface::Buffer> lut;
        std::unique_ptr<RenderHardwareInterface::ComputePipelineState> pipeline;
        RenderHardwareInterface::ResourceState state = RenderHardwareInterface::ResourceState::Common;
    };
}
