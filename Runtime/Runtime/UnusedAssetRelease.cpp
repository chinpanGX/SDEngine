#include "Runtime/UnusedAssetRelease.h"

#include <algorithm>
#include <format>

#include "Asset/BuiltinAssets.h"
#include "Core/Log.h"
#include "RenderPipeline/ModelUploader.h"
#include "RenderPipeline/Particles/ParticleMaterialCache.h"
#include "RenderPipeline/PostProcess/ProfileTextures.h"
#include "Runtime/ModelLibrary.h"
#include "Runtime/RenderExtractSystem.h"
#include "Scene/SceneAssetReferences.h"
#include "Scene/SceneManager.h"

namespace SDEngine
{
    bool UnusedAssetRelease::Update(const Scene::SceneManager& manager, Scene::Scene& scene,
                                    const RenderExtractContext& extracted, const UnusedAssetTargets& targets)
    {
        if (const uint32_t switches = manager.GetSwitchCount(); switches != this->switch_count)
        {
            this->switch_count = switches;
            this->is_release_pending = true;
        }
        if (!this->is_release_pending || manager.HasPendingLoad())
        {
            return false;
        }
        this->is_release_pending = false;

        const std::vector<AssetRef> references = Scene::CollectAssetReferences(scene);
        this->used_models.clear();
        const auto add_model = [this](uint32_t model) {
            if (!std::ranges::contains(this->used_models, model))
            {
                this->used_models.push_back(model);
            }
        };
        for (const AssetRef& reference : references)
        {
            if (const auto model = targets.models.FindLoadedModel(reference))
            {
                add_model(*model);
            }
        }
        // 抽出のあとに消えたエンティティも、このフレームでは描かれる。
        for (const RenderPipeline::RenderMeshItem& item : extracted.scene.meshes)
        {
            add_model(item.model);
        }
        for (const RenderPipeline::RenderMaterialRef& material : extracted.scene.materials)
        {
            if (material.model != RenderPipeline::NO_MODEL)
            {
                add_model(material.model);
            }
        }
        for (const RenderPipeline::ParticleBatch& batch : extracted.scene.particle_batches)
        {
            // ほかの描き方では model が 0 のままで、使っているモデルを指さない。
            if (batch.render_mode == RenderPipeline::ParticleRenderMode::Mesh)
            {
                add_model(batch.model);
            }
        }
        const uint32_t released_models = targets.models.ReleaseUnused(this->used_models, targets.uploader);
        const uint32_t released_textures =
            targets.materials != nullptr ? this->ReleaseMaterials(references, extracted, targets) : 0;
        if (released_models > 0 || released_textures > 0)
        {
            LogInfo("Render", std::format("使わないモデルとテクスチャを捨てた: モデル {}、テクスチャ {}",
                                          released_models, released_textures));
        }
        return true;
    }

    uint32_t UnusedAssetRelease::ReleaseMaterials(const std::vector<AssetRef>& references,
                                                  const RenderExtractContext& extracted,
                                                  const UnusedAssetTargets& targets)
    {
        RenderPipeline::MaterialCache& materials = *targets.materials;
        RenderPipeline::ParticleMaterialCache* const particles = targets.particle_materials;
        this->used_materials.clear();
        this->used_textures.clear();
        const auto add_material = [this, &targets](const AssetRef& reference) {
            if (targets.models.IsLitMaterialFile(reference) && !std::ranges::contains(this->used_materials, reference))
            {
                this->used_materials.push_back(reference);
            }
        };
        const auto add_texture = [this](const AssetRef& reference) {
            if (reference.guid != Guid{})
            {
                this->used_textures.push_back({.reference = reference, .is_srgb = true});
            }
        };
        for (const AssetRef& reference : references)
        {
            if (targets.models.IsLitMaterialFile(reference))
            {
                add_material(reference);
            }
            else
            {
                // Image の画像。画像でない参照は、画像の表に無いので、何も残さない。
                add_texture(reference);
            }
        }
        for (const RenderPipeline::RenderMaterialRef& material : extracted.scene.materials)
        {
            add_material(material.asset);
        }
        for (const RenderPipeline::ParticleBatch& batch : extracted.scene.particle_batches)
        {
            add_material(batch.material);
        }

        // 使っている材質を、メッシュ用と粒用に分けて、先に作る。切り替えた直後は、新しいシーンの材質がまだ
        // 無い。無いまま捨てると、その材質が使う画像（前のシーンと同じ画像）まで捨てる。
        this->lit_materials.clear();
        this->particle_materials.clear();
        for (const AssetRef& reference : this->used_materials)
        {
            const bool is_builtin_particle = reference == Asset::BuiltinAssets::GetDefaultParticleMaterial();
            bool is_particle = false;
            if (particles != nullptr && (particles->Contains(reference) || is_builtin_particle))
            {
                is_particle = true;
            }
            else if (is_builtin_particle)
            {
                // 粒の表が無ければ、引く先が無い。
                continue;
            }
            else if (!materials.Contains(reference))
            {
                is_particle = particles != nullptr && particles->IsParticleMaterial(Asset::AssetGuid(reference.guid));
            }
            if (is_particle)
            {
                (void)particles->Find(reference);
                this->particle_materials.push_back(reference);
            }
            else
            {
                (void)materials.Find(reference);
                this->lit_materials.push_back(reference);
            }
        }

        for (const RenderPipeline::UiImageItem& image : extracted.ui.images)
        {
            add_texture(image.texture);
        }
        for (const RenderPipeline::UiImageItem& image : extracted.ui.world_images)
        {
            add_texture(image.texture);
        }
        // 無効の Volume の Profile も入っている。
        const auto add_profile = [this](const RenderPipeline::VolumeProfile* profile) {
            if (profile != nullptr)
            {
                const auto textures = RenderPipeline::ListTextures(*profile);
                this->used_textures.insert(this->used_textures.end(), textures.begin(), textures.end());
            }
        };
        for (const RenderPipeline::VolumeInput& volume : extracted.scene.volumes)
        {
            add_profile(volume.profile);
        }
        add_profile(targets.default_profile);

        if (particles != nullptr)
        {
            particles->ReleaseUnused(this->particle_materials, this->used_textures);
        }
        return materials.ReleaseUnused(this->lit_materials, this->used_textures);
    }
}
