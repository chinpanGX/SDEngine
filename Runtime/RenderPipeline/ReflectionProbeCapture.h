#pragma once

#include <array>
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

    // Reflection Probe のキャプチャ。置いたとき、動かしたとき、環境を作り直したときに、プローブごとに
    // 6 面のキューブを作って鏡面プリフィルタを掛ける。ベイクはしない。
    // 6 面は、DeferredRenderer::CaptureReflectionProbes が、プローブの位置から 6 面のカメラで場面（不透明と空）を描き、
    // CopyFace でキューブに写す。そのあと Prefilter が鏡面のプリフィルタを掛ける。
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

        // 撮り直しが要るか（置いた、動かした、数が変わった、大気のパラメータが変わった）。要るなら、今の状態を覚えて、
        // true を返す（最初の 1 回は、キューブとプリフィルタを書ける状態にするバリアも積む）。
        [[nodiscard]] bool BeginCapture(RenderHardwareInterface::CommandList& commands,
                                        std::span<const ReflectionProbeData> probes,
                                        const std::array<float, 32>& atmosphere_params);

        // 次の BeginCapture で、必ず撮り直させる。シーンを切り替えたときに呼ぶ（同じ位置のプローブに、前のシーンの
        // 映り込みを残さないため）。
        void Invalidate() noexcept
        {
            this->captured_valid = false;
            this->clear_requested = true;
        }

        // 6 面のカメラで描いた Scene Color（ENV_CUBE_SIZE 四方）の SRV を、プローブ probe のキューブの face 面へ写す。
        void CopyFace(RenderHardwareInterface::CommandList& commands,
                      const RenderHardwareInterface::RootSignature& root, uint32_t probe, uint32_t face,
                      uint32_t scene_color_srv);

        // プローブ probe の 6 面がそろったあとに、鏡面のプリフィルタを作る。
        void Prefilter(RenderHardwareInterface::CommandList& commands,
                       const RenderHardwareInterface::RootSignature& root, uint32_t probe);
        // 6 面を写したキューブ（R16G16B16A16_FLOAT の画素（half4 を 8 バイトに詰める）。プローブ i は i * CUBE_TEXELS
        // 画素目から）。テストの読み戻し用。
        [[nodiscard]] RenderHardwareInterface::Buffer& GetCube() noexcept
        {
            return *this->cube;
        }

        [[nodiscard]] uint32_t GetProbeSrvIndex() const noexcept
        {
            return this->probe_buffer->GetSrvIndex();
        }

      private:
        ReflectionProbeCapture();

        std::unique_ptr<RenderHardwareInterface::Buffer> probe_buffer;
        std::unique_ptr<RenderHardwareInterface::Buffer> cube;
        std::unique_ptr<RenderHardwareInterface::Buffer> prefilter;
        std::unique_ptr<RenderHardwareInterface::ComputePipelineState> face_pipeline;
        std::unique_ptr<RenderHardwareInterface::ComputePipelineState> prefilter_pipeline;
        std::vector<Float3> captured_positions;
        std::array<float, 32> captured_atmosphere = {};
        // プリフィルタと同じ大きさの、0 のバッファ。撮り直す前に、前のシーンのプリフィルタを消すのに使う。
        std::unique_ptr<RenderHardwareInterface::Buffer> zero_upload;
        bool captured_valid = false;
        // 真なら、次の撮影の前にプリフィルタを 0 に戻す。6 面を描くときも、物はプローブのプリフィルタを読む。
        // 前のシーンの映り込みが残っていると、それが新しいキューブに写る。
        bool clear_requested = false;
        bool transitioned = false;
        bool warned_overflow = false;
    };
}
