#pragma once

// SCGI の Resolve、À-Trous、時間方向の混ぜ合わせ、アップサンプルを RenderGraph に足す（FR-GI-04）。
// 出力はフル解像度の放射照度（rgb）で、Deferred Lighting が scgi_irradiance として読む。

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

#include "Core/Result.h"
#include "RenderGraph/RenderGraphResources.h"
#include "RenderHardwareInterface/DescriptorIndexAllocator.h"
#include "RenderPipeline/Passes/SurfaceCacheResolvePass.h"

namespace SDEngine::RenderHardwareInterface
{
    class DescriptorHeap;
    class Device;
    class RootSignature;
    class ShaderCompiler;
    class Texture;
}

namespace SDEngine::RenderGraph
{
    class RenderGraph;
}

namespace SDEngine::RenderPipeline
{
    class SurfaceCache;
    struct SurfaceCacheGraphResources;

    // Resolve が読むフレームの入力。motion は無くてよい（IsValid でないとき、履歴は同じ画素を読む）。
    struct SurfaceCacheResolveInputs
    {
        RenderGraph::TextureHandle depth;
        RenderGraph::TextureHandle normal;
        RenderGraph::TextureHandle motion;
        RenderHardwareInterface::DescriptorIndex ring_index = 0;
        uint32_t frame_offset = 0;
        uint32_t width = 0;
        uint32_t height = 0;
    };

    class SurfaceCacheResolver
    {
      public:
        // shader_directory は Shaders/SurfaceCache（Resolve.hlsl などがある所）。
        [[nodiscard]] static Result<std::unique_ptr<SurfaceCacheResolver>> Create(
            RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap,
            const RenderHardwareInterface::RootSignature& root, RenderHardwareInterface::ShaderCompiler& compiler,
            const std::filesystem::path& shader_directory);
        ~SurfaceCacheResolver();
        SurfaceCacheResolver(const SurfaceCacheResolver&) = delete;
        SurfaceCacheResolver& operator=(const SurfaceCacheResolver&) = delete;

        // パスを足し、フル解像度の放射照度の取り込みのハンドルを返す。大きさが変わったら持続テクスチャを作り直し、履歴を捨てる。
        // resources は、同じ graph の cache.ImportResources の戻り値（AddGatherPass も同じ）。
        [[nodiscard]] Result<RenderGraph::TextureHandle> AddPasses(RenderGraph::RenderGraph& graph,
                                                                   const SurfaceCache& cache,
                                                                   const SurfaceCacheGraphResources& resources,
                                                                   const SurfaceCacheResolveInputs& inputs,
                                                                   const SurfaceCacheResolveSettings& settings);
        // GBuffer の深度と法線から、半解像度の画素ごとのサンプルを cache の gpu_samples に書くパスを足す
        // （FR-GI-03 決めたこと 5）。cache の Allocate より前に足す。
        void AddGatherPass(RenderGraph::RenderGraph& graph, SurfaceCache& cache,
                           const SurfaceCacheGraphResources& resources, const SurfaceCacheResolveInputs& inputs);

        // 次のフレームは履歴を混ぜない（シーンの読み直し、カメラの瞬間移動、テストの初期化）。
        void InvalidateHistory() noexcept;
        // 最後の AddPasses の出力（読み戻しのテスト用）。まだ無ければ nullptr。
        [[nodiscard]] RenderHardwareInterface::Texture* GetOutput() const noexcept;

      private:
        SurfaceCacheResolver() = default;
        [[nodiscard]] Result<void> EnsureTextures(uint32_t width, uint32_t height);

        RenderHardwareInterface::Device* device = nullptr;
        RenderHardwareInterface::DescriptorHeap* heap = nullptr;
        std::unique_ptr<SurfaceCacheResolvePass> resolve;
        std::unique_ptr<SurfaceCacheResolvePass> a_trous;
        std::unique_ptr<SurfaceCacheResolvePass> temporal;
        std::unique_ptr<SurfaceCacheResolvePass> upsample;
        std::unique_ptr<SurfaceCacheResolvePass> gather;
        // 半解像度の ping-pong 2 枚、半解像度の履歴 2 枚、フル解像度の出力。
        std::array<std::unique_ptr<RenderHardwareInterface::Texture>, 2> half;
        std::array<std::unique_ptr<RenderHardwareInterface::Texture>, 2> history;
        std::unique_ptr<RenderHardwareInterface::Texture> output;
        // shortcut: 大きさが変わったときの古いテクスチャは、GPU
        // の完了を待たずに消せないので、この持ち主が消えるまで持ち、
        // 記述子の番号も返さない。ウィンドウの大きさを何度も変えて番号が足りなくなったら、フレームの完了の柵で返す。
        std::vector<std::unique_ptr<RenderHardwareInterface::Texture>> retired;
        // パスごとの定数。96B あり PassFunction のキャプチャの上限（64B）を超えるので、ここに置いてポインタで渡す。
        // 次の AddPasses は、前のフレームのグラフの実行のあとに呼ばれる。
        std::vector<SurfaceCacheResolveConstants> pass_constants;
        SurfaceCacheResolveConstants gather_constants;
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t history_index = 0;
        bool history_valid = false;
    };
}
