#pragma once

#include <span>

#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/ModelUploader.h"
#include "RenderPipeline/RenderScene.h"

namespace SDEngine::RenderPipeline
{
    class MaterialCache;
    class RaytracingScene;
    class SkinningPass;

    // スキニングしたメッシュの BLAS を更新するパス（FR-GI-06。パスの名前は BlasUpdate）。
    // Skinning のパスのあと、TLAS の構築（RaytracingScene::Update）の前に登録する。
    // 作るか refit する BLAS が無いフレーム（ポーズが変わらないフレーム）は、パスを登録しない。
    class BlasUpdatePass
    {
      public:
        // SkinningPass::Prepare のあとに、毎フレーム呼ぶ。引数は、グラフの実行が終わるまで生かす。
        // material_cache は RaytracingScene::Update と同じ（半透明のプリミティブを BLAS に入れない）。
        // acceleration_structures は、同じ graph の RaytracingScene::ImportAccelerationStructures の戻り値。
        void AddPass(RenderGraph::RenderGraph& graph, RaytracingScene& raytracing_scene,
                     const RenderScene& render_scene, std::span<const GpuModel> gpu_models,
                     MaterialCache* material_cache, const SkinningPass& skinning_pass,
                     RenderGraph::BufferHandle acceleration_structures);

      private:
        // 実行のラムダが捕まえるのを this だけにするために、今のフレームの引数を持つ。
        RaytracingScene* raytracing = nullptr;
        const RenderScene* scene = nullptr;
        std::span<const GpuModel> models;
        MaterialCache* materials = nullptr;
        const SkinningPass* skinning = nullptr;
    };
}
