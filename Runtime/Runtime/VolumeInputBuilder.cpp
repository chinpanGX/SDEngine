#include "Runtime/VolumeInputBuilder.h"

#include <algorithm>
#include <utility>

#include "Asset/AssetRegistry.h"
#include "Scene/EntityInfo.h"
#include "Scene/LocalToWorld.h"
#include "Scene/Scene.h"
#include "Scene/Volume.h"

namespace SDEngine
{
    VolumeProfileResolver MakeGuidProfileResolver(const Asset::AssetRegistry& registry, VolumeProfileByPath by_path)
    {
        return [&registry, by_path = std::move(by_path)](std::string_view reference) {
            const auto path = registry.FindPath(reference);
            return path ? by_path(*path) : nullptr;
        };
    }

    void VolumeInputBuilder::Build(Scene::Scene& scene, const VolumeProfileResolver& resolve_profile,
                                   std::vector<RenderPipeline::VolumeInput>& out)
    {
        out.clear();
        ++this->frame;
        size_t seen_count = 0;
        scene.ForEach<Scene::Volume>([&](Scene::Entity entity) {
            const Scene::Volume& volume = entity.Read<Scene::Volume>();
            RenderPipeline::VolumeInput input;
            input.entity = entity.GetGuid();
            input.entity_index = entity.GetPickId();
            input.mode = volume.mode == Scene::VolumeMode::Local ? RenderPipeline::VolumeMode::Local
                                                                 : RenderPipeline::VolumeMode::Global;
            input.shape = volume.shape == Scene::VolumeShape::Sphere ? RenderPipeline::VolumeShape::Sphere
                                                                     : RenderPipeline::VolumeShape::Box;
            input.center = volume.center;
            input.size = volume.size;
            input.radius = volume.radius;
            input.blend_distance = volume.blend_distance;
            input.weight = volume.weight;
            input.priority = volume.priority;
            input.enabled = volume.enabled;
            input.profile = resolve_profile(volume.profile);
            // ワールド行列は UpdateTransforms が書く。まだ無いときは単位行列。
            if (entity.Has<Scene::LocalToWorld>())
            {
                input.local_to_world = entity.Read<Scene::LocalToWorld>().matrix;
            }
            if (entity.Has<Scene::EntityInfo>())
            {
                const Scene::EntityInfo& info = entity.Read<Scene::EntityInfo>();
                // 非アクティブなエンティティの Volume は効かない。Layer は 0〜31 に収まらないときは、どの Layer
                // にも含まれない。
                input.enabled = input.enabled && info.is_active;
                input.layer = info.layer >= 0 ? static_cast<uint32_t>(info.layer) : 32u;
            }

            // 有効になった時点で、新しい番号を振る。
            auto [it, inserted] = this->entries.try_emplace(entity.GetGuid());
            Entry& entry = it->second;
            if (inserted || (input.enabled && !entry.was_enabled))
            {
                entry.order = this->next_order++;
            }
            entry.was_enabled = input.enabled;
            entry.last_seen = this->frame;
            ++seen_count;
            input.registration_order = entry.order;
            out.push_back(input);
        });

        // 消えた Volume の項目を捨てる（同じ GUID で作り直したら、新しい Volume として番号を振る）。
        if (seen_count != this->entries.size())
        {
            std::erase_if(this->entries, [this](const auto& item) { return item.second.last_seen != this->frame; });
        }
    }
}
