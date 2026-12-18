#include "pch.h"

#include "RenderPipeline/Passes/BlasUpdatePass.h"

#include "Core/Assert.h"
#include "RenderPipeline/RaytracingScene.h"

namespace SDEngine::RenderPipeline
{
    void BlasUpdatePass::AddPass(RenderGraph::RenderGraph& graph, RaytracingScene& raytracing_scene,
                                 const RenderScene& render_scene, std::span<const GpuModel> gpu_models,
                                 MaterialCache* material_cache, const SkinningPass& skinning_pass,
                                 RenderGraph::BufferHandle acceleration_structures)
    {
        if (raytracing_scene.CountPendingSkinnedBlas(render_scene, gpu_models, material_cache, skinning_pass) == 0)
        {
            return;
        }
        this->raytracing = &raytracing_scene;
        this->scene = &render_scene;
        this->models = gpu_models;
        this->materials = material_cache;
        this->skinning = &skinning_pass;
        BlasUpdatePass* self = this;
        graph.AddPass(
            "BlasUpdate",
            [acceleration_structures](RenderGraph::RenderGraphBuilder& builder) {
                builder.AllowPassCulling(false);
                builder.Write(acceleration_structures, RenderGraph::Access::AccelerationStructureWrite);
            },
            [self](RenderGraph::RenderGraphContext& context) {
                const auto updated = self->raytracing->UpdateSkinnedBlas(
                    context.GetCommandList(), *self->scene, self->models, self->materials, *self->skinning);
                Check(updated.has_value(), "スキニングした BLAS の更新に失敗した");
            });
    }
}
