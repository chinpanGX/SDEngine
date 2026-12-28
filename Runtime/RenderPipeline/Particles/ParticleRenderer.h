#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

#include "Core/Result.h"
#include "RenderPipeline/Particles/ParticleDraw.h"
#include "RenderPipeline/Particles/ParticleMaterial.h"

namespace SDEngine::RenderHardwareInterface
{
    class DescriptorHeap;
    class Device;
    class FrameResources;
    class GraphicsPipelineState;
    class RootSignature;
    class ShaderCompiler;
}

namespace SDEngine::RenderPipeline
{
    struct RenderScene;
    struct RenderView;
    struct TransparentDrawItem;

    // 粒を、カメラを向く四角で、半透明の並びに入れて描く。Particle System 1 つを、1 回の描画にまとめる。
    // 呼ぶのは、コマンドを記録するスレッド 1 本だけ。定常状態では、ヒープを確保しない。
    class ParticleRenderer
    {
      public:
        // 1 回の AppendDraws で描く粒の上限（アップロードのリングを使い切らないため）。超えた部品は、出た順の
        // 初めから入る数だけを描き、そのあとの部品は描かない。
        static constexpr uint32_t MAX_PARTICLE_COUNT = 65536;

        // root は、呼ぶ側が持つ。この ParticleRenderer より長く生かす。
        [[nodiscard]] static Result<std::unique_ptr<ParticleRenderer>> Create(
            RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap,
            RenderHardwareInterface::FrameResources& frames, const RenderHardwareInterface::RootSignature& root,
            RenderHardwareInterface::ShaderCompiler& compiler, const std::filesystem::path& shader_directory);
        ~ParticleRenderer();

        // 粒と定数をアップロードのリングへ写し、部品 1 つに 1 つの描画項目を draws の終わりに足す。
        // FrameResources::BeginFrame と EndFrame のあいだに呼ぶ。view.particle_materials が nullptr のとき、
        // カメラが無いとき、材質を引けない部品は、何も足さない。
        void AppendDraws(const RenderScene& scene, const RenderView& view, std::vector<TransparentDrawItem>& draws);

        // Alpha と Premultiply は、同じものを返す（どちらも、シェーダが透明度を掛けた色を出す）。
        [[nodiscard]] const RenderHardwareInterface::GraphicsPipelineState& GetPipeline(
            ParticleBlendMode blend) const noexcept;

      private:
        // 材質を引けた部品。
        struct Pending
        {
            uint32_t batch = 0;
            uint32_t count = 0;
            ParticleMaterialGpu material;
        };

        explicit ParticleRenderer(RenderHardwareInterface::FrameResources& frames);

        RenderHardwareInterface::FrameResources& frames;
        // 0 が Alpha と Premultiply、1 が Additive、2 が Multiply。
        std::array<std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState>, 3> pipelines;
        // 毎フレーム使い回す（容量を残す）。
        std::vector<Pending> pending;
        std::vector<uint32_t> order;
        bool limit_warned = false;
    };
}
