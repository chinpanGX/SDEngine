#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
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
    enum class DiffuseModel : uint32_t;
    struct GpuModel;
    struct RenderScene;
    struct RenderView;
    struct TransparentDrawItem;

    // 粒を、四角かメッシュで、半透明の並びに入れて描く。Particle System 1 つを、1 回の描画（Mesh は、メッシュの
    // 部分ごとに 1 回）にまとめる。
    // 呼ぶのは、コマンドを記録するスレッド 1 本だけ。定常状態では、ヒープを確保しない。
    class ParticleRenderer
    {
      public:
        // 1 回の AppendDraws で描く粒の上限（アップロードのリングを使い切らないため）。超えた部品は、出た順の
        // 初めから入る数だけを描き、そのあとの部品は描かない。
        static constexpr uint32_t MAX_PARTICLE_COUNT = 39321;
        // 2 つの画面を 2 フレーム分描いても、リング（32 MiB）に UI などの分が残る大きさ。
        static_assert(uint64_t{MAX_PARTICLE_COUNT} * sizeof(ParticleDrawData) <= 3ull * 1024 * 1024);

        // 0 と 1 が Alpha と Premultiply、2 と 3 が Additive、4 と 5 が Multiply。偶数は表だけ、奇数は両面。
        using Pipelines = std::array<std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState>, 6>;

        // root は、呼ぶ側が持つ。この ParticleRenderer より長く生かす。
        [[nodiscard]] static Result<std::unique_ptr<ParticleRenderer>> Create(
            RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap,
            RenderHardwareInterface::FrameResources& frames, const RenderHardwareInterface::RootSignature& root,
            RenderHardwareInterface::ShaderCompiler& compiler, const std::filesystem::path& shader_directory,
            DiffuseModel diffuse_model);
        // 光を受ける PSO を作る。
        [[nodiscard]] static Result<Pipelines> CreateLitPipelines(RenderHardwareInterface::Device& device,
                                                                  const RenderHardwareInterface::RootSignature& root,
                                                                  RenderHardwareInterface::ShaderCompiler& compiler,
                                                                  const std::filesystem::path& shader_directory,
                                                                  DiffuseModel diffuse_model);
        ~ParticleRenderer();

        // GPU が今の PSO を使い終わってから呼ぶ。
        void SetLitPipelines(Pipelines new_pipelines) noexcept;

        // 粒と定数をアップロードのリングへ写し、部品 1 つに 1 つの描画項目（Mesh は、メッシュの部分ごとに 1 つ）
        // を draws の終わりに足す。
        // FrameResources::BeginFrame と EndFrame のあいだに呼ぶ。view.particle_materials が nullptr のとき、
        // カメラが無いとき、材質を引けない部品、メッシュが models に無い部品は、何も足さない。
        void AppendDraws(const RenderScene& scene, const RenderView& view, std::span<const GpuModel> models,
                         std::vector<TransparentDrawItem>& draws);

        // 直前の AppendDraws が、境目をぼかす部品を 1 つでも足したか。真なら、不透明の深度の写しが要る。
        [[nodiscard]] bool HasSoftParticles() const noexcept
        {
            return this->has_soft_particles;
        }

        // Alpha と Premultiply は、同じものを返す（どちらも、シェーダが透明度を掛けた色を出す）。
        [[nodiscard]] const RenderHardwareInterface::GraphicsPipelineState& GetPipeline(ParticleBlendMode blend,
                                                                                        bool double_sided,
                                                                                        bool lit) const noexcept;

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
        Pipelines pipelines;
        Pipelines lit_pipelines;
        // 毎フレーム使い回す（容量を残す）。
        std::vector<Pending> pending;
        std::vector<uint32_t> order;
        bool limit_warned = false;
        bool has_soft_particles = false;
    };
}
