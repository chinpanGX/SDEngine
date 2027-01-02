#include "pch.h"

#include "RenderPipeline/DeferredRenderer.h"

#include <cmath>
#include <cstring>

#include "Core/Assert.h"
#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/UploadRingBuffer.h"
#include "RenderPipeline/FrameConstants.h"
#include "RenderPipeline/LitMaterial.h"
#include "RenderPipeline/Particles/ParticleRenderer.h"
#include "RenderPipeline/Passes/TransparentPass.h"
#include "RenderPipeline/Toon/MToonObjectConstants.h"
#include "RenderPipeline/Toon/ToonAlpha.h"
#include "Shaders/MToonOutline.h"
#include "Shaders/MToonShading.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        namespace Rhi = RenderHardwareInterface;
    }

    void DeferredRenderer::PrepareDraws(const RenderScene& scene, const RenderView& view,
                                        std::span<const GpuModel> models, MaterialCache& materials,
                                        bool keep_ssr_history)
    {
        DeferredPassData& d = this->data;
        d.draws.clear();
        d.transparent_draws.clear();
        d.toon_draws.clear();
        d.toon_outline_draws.clear();
        d.punctual_light_count = 0;
        d.shadow_cascade_count = 0;
        d.shadow_atlas.tiles.clear();
        d.shadow_atlas.lights.clear();
        if (!view.camera)
        {
            return;
        }

        this->toon_list.Build(scene);
        uint32_t primitive_total = 0;
        for (const RenderMeshItem& item : scene.meshes)
        {
            if (item.model < models.size() && item.mesh < models[item.model].meshes.size())
            {
                const auto count = static_cast<uint32_t>(models[item.model].meshes[item.mesh].primitives.size());
                primitive_total += count;
            }
        }
        // MToon の物体の定数は、ObjectConstants MTOON_OBJECT_SLOTS 個分（MToonObjectConstants）。Lit の分は 1 個で
        // 数えてあるので、MToon の項目は残りを足す。
        primitive_total += static_cast<uint32_t>(this->toon_list.Entries().size()) * (MTOON_OBJECT_SLOTS - 1);
        const uint64_t size = sizeof(FrameConstants) + static_cast<uint64_t>(primitive_total) * sizeof(ObjectConstants);
        const auto allocation = this->frames.GetUploadRing().Allocate(size);
        Check(allocation.has_value(), "フレームの定数をリングから取れない");
        Check(allocation->offset + size <= UINT32_MAX, "リングのオフセットが 32 ビットに入らない");
        ObjectConstantsRing ring{.base = allocation->data.data(),
                                 .base_offset = static_cast<uint32_t>(allocation->offset),
                                 .capacity = primitive_total};

        const float aspect = static_cast<float>(view.width) / static_cast<float>(view.height);
        const MToonLight toon_light = this->WriteFrameConstants(scene, view, aspect, keep_ssr_history, ring);
        this->AppendLitDraws(scene, view, models, materials, ring);
        this->AppendToonDraws(scene, view, models, toon_light, ring);
        this->particle_renderer->AppendDraws(scene, view, models, d.transparent_draws);
        // メッシュと粒のあとに足す。同じ距離なら、Canvas が粒の上に出る。
        this->AppendWorldUi(view, materials);
        SortTransparentBackToFront(d.transparent_draws);
        this->PrepareShadows(scene, view, aspect, this->WriteClusterConstants(scene, view));
    }

    void DeferredRenderer::AppendLitDraws(const RenderScene& scene, const RenderView& view,
                                          std::span<const GpuModel> models, MaterialCache& materials,
                                          ObjectConstantsRing& ring)
    {
        DeferredPassData& d = this->data;
        const uint32_t white = materials.GetWhiteTextureIndex();
        for (uint32_t item_index = 0; item_index < scene.meshes.size(); ++item_index)
        {
            const RenderMeshItem& item = scene.meshes[item_index];
            // まだ GPU に載せていないモデル（meshes が空）の項目は描かない。
            if (item.model >= models.size() || item.mesh >= models[item.model].meshes.size())
            {
                continue;
            }
            const GpuModel& model = models[item.model];
            uint32_t primitive_index = 0;
            for (const GpuPrimitive& primitive : model.meshes[item.mesh].primitives)
            {
                const RenderMaterialRef* reference = primitive_index < item.material_count
                                                         ? &scene.materials[item.material_first + primitive_index]
                                                         : nullptr;
                ++primitive_index;

                // VRM（MToon）のマテリアルは、Lit の描画項目に入れず、Toon の Forward+ で描く（下の ToonDrawList の
                // loop）。
                if (reference != nullptr && reference->mtoon)
                {
                    continue;
                }

                LitMaterialGpu converted;
                const LitMaterialGpu* material = nullptr;
                if (reference != nullptr && reference->asset.guid != Guid{})
                {
                    material = materials.Find(reference->asset);
                }
                else
                {
                    // モデルのマテリアル。指したモデルをまだ載せていないときは、プリミティブが持つもの。
                    const GpuModel* material_model = &model;
                    const GpuMaterial* gpu_material = &model.materials[primitive.material];
                    if (reference != nullptr && reference->model != NO_MODEL)
                    {
                        Check(reference->model < models.size(), "描画項目のマテリアルのモデルの番号が表の外");
                        if (reference->material < models[reference->model].materials.size())
                        {
                            material_model = &models[reference->model];
                            gpu_material = &material_model->materials[reference->material];
                        }
                    }
                    converted = MakeLitMaterial(*gpu_material, *material_model, white);
                    material = &converted;
                }
                if (material == nullptr)
                {
                    continue;
                }

                ObjectConstants object = {};
                StoreAffineColumns(item.world, object.world_column0, object.world_column1, object.world_column2);
                StoreAffineColumns(item.previous_world, object.previous_world_column0, object.previous_world_column1,
                                   object.previous_world_column2);
                object.base_color = material->base_color;
                object.emission_color = material->emission_color;
                object.metallic = material->metallic;
                object.smoothness = material->smoothness;
                object.occlusion_strength = material->occlusion_strength;
                object.alpha_cutoff = material->alpha_cutoff;
                object.base_texture = material->base_texture;
                object.metallic_gloss_texture = material->metallic_gloss_texture;
                object.occlusion_texture = material->occlusion_texture;
                object.emission_texture = material->emission_texture;
                object.flags = (material->has_metallic_gloss_map ? OBJECT_FLAG_METALLIC_GLOSS_MAP : 0) |
                               (material->has_normal_map ? OBJECT_FLAG_NORMAL_MAP : 0);
                object.normal_texture = material->normal_texture;
                object.normal_scale = material->normal_scale;
                Check(ring.count < ring.capacity, "物体の定数の数が、数えた数を超えた");
                const uint64_t object_offset = sizeof(FrameConstants) + uint64_t{ring.count} * sizeof(ObjectConstants);
                std::memcpy(ring.base + object_offset, &object, sizeof(object));
                ++ring.count;

                // スキンのあるメッシュは、変形後の頂点のバッファを読む。
                Rhi::DescriptorIndex vertex_srv = primitive.vertices->GetSrvIndex();
                static_cast<void>(this->skinning->FindDeformed(item_index, primitive_index - 1, vertex_srv));
                const DeferredDrawItem draw = {.vertex_index = vertex_srv,
                                               .previous_vertex_index = vertex_srv,
                                               .index_index = primitive.indices->GetSrvIndex(),
                                               .index_count = primitive.index_count,
                                               .object_offset = ring.base_offset + static_cast<uint32_t>(object_offset),
                                               .double_sided = material->double_sided};
                if (material->transparent)
                {
                    // 物体の中心（ワールド行列の移動）のカメラからの距離。
                    const float dx = item.world.m[3][0] - view.camera->position.x;
                    const float dy = item.world.m[3][1] - view.camera->position.y;
                    const float dz = item.world.m[3][2] - view.camera->position.z;
                    d.transparent_draws.push_back({.draw = draw,
                                                   .sort_distance = std::sqrt(dx * dx + dy * dy + dz * dz),
                                                   .order = static_cast<uint32_t>(d.transparent_draws.size())});
                }
                else
                {
                    d.draws.push_back(draw);
                }
            }
        }
    }

    void DeferredRenderer::AppendToonDraws(const RenderScene& scene, const RenderView& view,
                                           std::span<const GpuModel> models, const MToonLight& light,
                                           ObjectConstantsRing& ring)
    {
        DeferredPassData& d = this->data;
        // MToon の描画項目。ToonDrawList の項目ごとに、物体の定数（光と環境光の倍率を含む）を書く。MToon のマテリアルの
        // 番号が表の外のものは描かない。
        for (const ToonDrawList::Entry& entry : this->toon_list.Entries())
        {
            const RenderMeshItem& item = scene.meshes[entry.mesh_item];
            if (item.model >= models.size() || item.mesh >= models[item.model].meshes.size())
            {
                continue;
            }
            const GpuModel& model = models[item.model];
            const uint32_t primitive_index = entry.material_slot - item.material_first;
            if (primitive_index >= model.meshes[item.mesh].primitives.size())
            {
                continue;
            }
            const GpuPrimitive& primitive = model.meshes[item.mesh].primitives[primitive_index];
            const RenderMaterialRef& reference = scene.materials[entry.material_slot];
            const GpuModel& toon_model =
                reference.model != NO_MODEL && reference.model < models.size() ? models[reference.model] : model;
            const uint32_t toon_index = reference.model != NO_MODEL ? reference.material : primitive.material;
            if (toon_index >= toon_model.mtoon_materials.size())
            {
                continue;
            }
            const MToonMaterialGpu& toon_material = toon_model.mtoon_materials[toon_index];
            const MToonObjectConstants toon_object = MakeMToonObjectConstants(
                toon_material, item.world, item.previous_world, 1.0f, light, scene.environment_intensity);
            const uint64_t toon_offset = sizeof(FrameConstants) + uint64_t{ring.count} * sizeof(ObjectConstants);
            Check(ring.count + MTOON_OBJECT_SLOTS <= ring.capacity, "MToon の物体の定数が、数えた数を超えた");
            std::memcpy(ring.base + toon_offset, &toon_object, sizeof(toon_object));
            ring.count += MTOON_OBJECT_SLOTS;
            Rhi::DescriptorIndex toon_vertex_srv = primitive.vertices->GetSrvIndex();
            static_cast<void>(this->skinning->FindDeformed(entry.mesh_item, primitive_index, toon_vertex_srv));
            // 前フレームの変形後の頂点。スキン無しは今と同じ（モーションベクトルの式を変えない）。
            Rhi::DescriptorIndex toon_previous_vertex_srv = toon_vertex_srv;
            static_cast<void>(
                this->skinning->FindPreviousDeformed(entry.mesh_item, primitive_index, toon_previous_vertex_srv));
            const DeferredDrawItem toon_draw = {.vertex_index = toon_vertex_srv,
                                                .previous_vertex_index = toon_previous_vertex_srv,
                                                .index_index = primitive.indices->GetSrvIndex(),
                                                .index_count = primitive.index_count,
                                                .object_offset = ring.base_offset + static_cast<uint32_t>(toon_offset),
                                                .double_sided = toon_material.double_sided};
            const Asset::AlphaMode alpha_mode = toon_material.blend        ? Asset::AlphaMode::Blend
                                                : toon_material.alpha_mask ? Asset::AlphaMode::Mask
                                                                           : Asset::AlphaMode::Opaque;
            const ToonAlphaState alpha_state =
                ResolveToonAlphaState({.alpha_mode = alpha_mode,
                                       .alpha_cutoff = toon_material.alpha_cutoff,
                                       .transparent_with_z_write = toon_material.transparent_with_z_write,
                                       .render_queue_offset_number = toon_material.render_queue_offset});
            if (alpha_state.pass == ToonPass::Transparent)
            {
                // BLEND は Depth Prepass に入れず、Transparent のパスで、renderQueueOffsetNumber、距離の順に描く。
                const float dx = item.world.m[3][0] - view.camera->position.x;
                const float dy = item.world.m[3][1] - view.camera->position.y;
                const float dz = item.world.m[3][2] - view.camera->position.z;
                d.transparent_draws.push_back({.draw = toon_draw,
                                               .sort_distance = std::sqrt(dx * dx + dy * dy + dz * dz),
                                               .order = static_cast<uint32_t>(d.transparent_draws.size()),
                                               .queue_offset = alpha_state.queue_offset,
                                               .toon = true,
                                               .depth_write = alpha_state.depth_write});
            }
            else
            {
                d.toon_draws.push_back(toon_draw);
                if (ShouldDrawOutline(toon_material.outline_width_mode, alpha_mode))
                {
                    d.toon_outline_draws.push_back(toon_draw);
                }
            }
        }
    }
}
