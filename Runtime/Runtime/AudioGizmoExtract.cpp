#include "Runtime/AudioGizmoExtract.h"

#include <algorithm>
#include <cmath>
#include <optional>

#include "Scene/Audio/AudioListener.h"
#include "Scene/Audio/AudioPose.h"
#include "Scene/Audio/AudioSource.h"
#include "Scene/Audio/AudioSpatialMath.h"
#include "Scene/Hierarchy.h"
#include "Scene/Scene.h"

namespace SDEngine
{
    namespace
    {
        // 球の端（中心の成分の絶対値のいちばん大きいもの + 半径）の上限（メートル）。
        // 線のシェーダは、画面の上の 2 点の差の 2 乗の和を float で求める。垂直の視野角 1 度、描く先 16384 画素でも、
        // この上限までの点なら、その値が float に入る。
        constexpr double MAX_RANGE_EXTENT = 1'000'000'000.0;

        [[nodiscard]] bool IsFinite(const Vector3& value)
        {
            return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
        }

        // 収めた半径で描くと、距離と違う球になる。描けない球は、足さない。
        void AppendRange(const Vector3& center, float radius, std::vector<RenderPipeline::ColliderGizmoInput>& out)
        {
            if (radius <= 0.0f)
            {
                return;
            }
            const double reach =
                static_cast<double>(std::max({std::abs(center.x), std::abs(center.y), std::abs(center.z)}));
            if (reach + static_cast<double>(radius) > MAX_RANGE_EXTENT)
            {
                return;
            }
            RenderPipeline::ColliderGizmoInput sphere;
            sphere.shape = RenderPipeline::ColliderGizmoShape::Sphere;
            sphere.position = {center.x, center.y, center.z};
            sphere.radius = radius;
            out.push_back(std::move(sphere));
        }

        // ライト、カメラ、Volume のアイコンか、先に足した音のアイコンが、そのエンティティにあるか。
        [[nodiscard]] bool HasIcon(const RenderPipeline::RenderScene& render_scene, uint32_t entity_index)
        {
            const auto is_same = [entity_index](const auto& item) { return item.entity_index == entity_index; };
            return std::ranges::any_of(render_scene.lights, is_same) ||
                   std::ranges::any_of(render_scene.cameras, is_same) ||
                   std::ranges::any_of(render_scene.volumes, is_same) ||
                   std::ranges::any_of(render_scene.audio_icons, is_same);
        }

        void AppendIcon(RenderPipeline::RenderScene& render_scene, RenderPipeline::RenderAudioIconKind kind,
                        const Vector3& position, uint32_t entity_index)
        {
            // 位置が有限でないと、画面の上の位置が決まらない。
            if (!IsFinite(position) || HasIcon(render_scene, entity_index))
            {
                return;
            }
            render_scene.audio_icons.push_back(
                {.kind = kind, .position = {position.x, position.y, position.z}, .entity_index = entity_index});
        }
    }

    void ExtractAudioRanges(Scene::Scene& scene, std::span<const Guid> selection,
                            std::vector<RenderPipeline::ColliderGizmoInput>& out)
    {
        out.clear();
        for (const Guid& guid : selection)
        {
            const std::optional<Scene::Entity> entity = scene.FindEntity(guid);
            if (!entity || !entity->Has<Scene::AudioSource>() || !Scene::IsActiveInHierarchy(scene, *entity))
            {
                continue;
            }
            const Scene::AudioSource& source = entity->Read<Scene::AudioSource>();
            if (!source.enabled)
            {
                continue;
            }
            const Scene::AudioSpatialSettings settings = Scene::GetAudioSpatialSettings(source);
            // 位置を見ない音は、距離で変わらないので、球を描かない。
            if (settings.spatial_blend == 0.0f)
            {
                continue;
            }
            const Vector3 center = Scene::GetAudioSourcePosition(scene, *entity);
            if (!IsFinite(center))
            {
                continue;
            }
            AppendRange(center, settings.min_distance, out);
            AppendRange(center, settings.max_distance, out);
        }
    }

    void ExtractAudioIcons(Scene::Scene& scene, RenderPipeline::RenderScene& render_scene)
    {
        render_scene.audio_icons.clear();
        // 部品には足した順が無い。両方を持つエンティティのアイコンを決めるため、Audio Source を先に集める。
        scene.ForEach<Scene::AudioSource>([&](Scene::Entity entity) {
            if (entity.Read<Scene::AudioSource>().enabled && Scene::IsActiveInHierarchy(scene, entity))
            {
                AppendIcon(render_scene, RenderPipeline::RenderAudioIconKind::Source,
                           Scene::GetAudioSourcePosition(scene, entity), entity.GetPickId());
            }
        });
        scene.ForEach<Scene::AudioListener>([&](Scene::Entity entity) {
            if (entity.Read<Scene::AudioListener>().enabled && Scene::IsActiveInHierarchy(scene, entity))
            {
                AppendIcon(render_scene, RenderPipeline::RenderAudioIconKind::Listener,
                           Scene::GetAudioListenerPose(scene, entity).position, entity.GetPickId());
            }
        });
    }
}
