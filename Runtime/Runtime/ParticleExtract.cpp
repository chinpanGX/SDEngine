#include "Runtime/ParticleExtract.h"

#include <cmath>
#include <cstdint>

#include "Scene/Hierarchy.h"
#include "Scene/Particles/ParticleLimits.h"
#include "Scene/Particles/ParticlePlayback.h"
#include "Scene/Particles/ParticleScene.h"
#include "Scene/Particles/ParticleSimulation.h"
#include "Scene/Particles/ParticleSystem.h"
#include "Scene/Particles/ParticleSystemRenderer.h"
#include "Scene/Scene.h"

namespace SDEngine
{
    namespace
    {
        constexpr float RADIANS_PER_DEGREE = 0.017453292519943295f;

        // RenderPipeline は Scene を参照しないので、同じ並びの enum を持つ。番号のまま写す。
        static_assert(static_cast<int32_t>(RenderPipeline::ParticleSortMode::None) ==
                      static_cast<int32_t>(Scene::ParticleSortMode::None));
        static_assert(static_cast<int32_t>(RenderPipeline::ParticleSortMode::ByDistance) ==
                      static_cast<int32_t>(Scene::ParticleSortMode::ByDistance));
        static_assert(static_cast<int32_t>(RenderPipeline::ParticleSortMode::OldestInFront) ==
                      static_cast<int32_t>(Scene::ParticleSortMode::OldestInFront));
        static_assert(static_cast<int32_t>(RenderPipeline::ParticleSortMode::YoungestInFront) ==
                      static_cast<int32_t>(Scene::ParticleSortMode::YoungestInFront));

        // スクリプトは、有限でない値の粒を書ける。GPU に渡すと、四角が画面の全部に広がることがある。
        [[nodiscard]] bool IsDrawable(const RenderPipeline::ParticleDrawData& data, float lifetime) noexcept
        {
            return std::isfinite(data.position.x) && std::isfinite(data.position.y) &&
                   std::isfinite(data.position.z) && std::isfinite(data.width) && std::isfinite(data.height) &&
                   std::isfinite(data.color.r) && std::isfinite(data.color.g) && std::isfinite(data.color.b) &&
                   std::isfinite(data.color.a) && std::isfinite(data.rotation) && std::isfinite(data.age) &&
                   !std::isnan(lifetime);
        }
    }

    void ExtractParticles(Scene::Scene& scene, RenderPipeline::RenderScene& out)
    {
        Scene::ParticleScene* particle_scene = scene.GetParticleScene();
        if (particle_scene == nullptr)
        {
            return;
        }
        for (const Scene::ParticleInstance& instance : particle_scene->GetInstances())
        {
            const std::span<const Scene::Particle> particles = instance.simulation.GetParticles();
            if (particles.empty())
            {
                continue;
            }
            // 粒の状態は entt の番号しか持たないので、選択用の番号（番号 + 1）でエンティティを引く。
            const std::optional<Scene::Entity> found =
                scene.FindEntityByPickId(static_cast<uint32_t>(entt::to_integral(instance.entity)) + 1);
            if (!found)
            {
                continue;
            }
            Scene::Entity entity = *found;
            if (!entity.Has<Scene::ParticleSystem>() || !entity.Has<Scene::ParticleSystemRenderer>() ||
                !Scene::IsActiveInHierarchy(scene, entity))
            {
                continue;
            }
            const Scene::ParticleSystem& system = entity.Read<Scene::ParticleSystem>();
            const Scene::ParticleSystemRenderer& renderer = entity.Read<Scene::ParticleSystemRenderer>();
            // 材質を選んでいない部品は、描く側でも引けないので、ここで除く。
            if (!system.enabled || !renderer.enabled || renderer.material == AssetRef{})
            {
                continue;
            }
            // 位置と回転だけの行列。拡大は、position_scale と size_scale に入っているので、二重に掛けない。
            const Matrix4x4 world = Scene::ComputeParticleWorld(scene, entity);
            const bool is_local = system.simulation_space == Scene::ParticleSimulationSpace::Local;
            RenderPipeline::ParticleBatch batch;
            batch.first_particle = static_cast<uint32_t>(out.particles.size());
            batch.material = renderer.material;
            batch.sort_mode = static_cast<RenderPipeline::ParticleSortMode>(renderer.sort_mode);
            batch.min_screen_size = renderer.min_particle_size;
            batch.max_screen_size = renderer.max_particle_size;
            batch.center = {world.m[3][0], world.m[3][1], world.m[3][2]};
            if (system.texture_sheet_animation_enabled)
            {
                batch.sheet_columns =
                    static_cast<uint32_t>(Scene::LimitTextureSheetTiles(system.texture_sheet_tiles_x));
                batch.sheet_rows = static_cast<uint32_t>(Scene::LimitTextureSheetTiles(system.texture_sheet_tiles_y));
            }
            for (const Scene::Particle& particle : particles)
            {
                RenderPipeline::ParticleDrawData data;
                data.position = particle.position;
                if (is_local)
                {
                    const float x = particle.position.x * instance.position_scale.x;
                    const float y = particle.position.y * instance.position_scale.y;
                    const float z = particle.position.z * instance.position_scale.z;
                    data.position = {x * world.m[0][0] + y * world.m[1][0] + z * world.m[2][0] + world.m[3][0],
                                     x * world.m[0][1] + y * world.m[1][1] + z * world.m[2][1] + world.m[3][1],
                                     x * world.m[0][2] + y * world.m[1][2] + z * world.m[2][2] + world.m[3][2]};
                }
                const float size = Scene::GetParticleSize(system, particle);
                data.width = size * instance.size_scale.x;
                data.height = size * instance.size_scale.y;
                data.color = Scene::GetParticleColor(system, particle);
                data.rotation = particle.rotation * RADIANS_PER_DEGREE;
                data.age = particle.age;
                data.frame = static_cast<float>(Scene::GetParticleFrame(system, particle));
                // 世界の値に直したあとで見る。拡大や行列を掛けて、有限でなくなることがあるため。
                if (IsDrawable(data, particle.lifetime))
                {
                    out.particles.push_back(data);
                }
            }
            batch.particle_count = static_cast<uint32_t>(out.particles.size()) - batch.first_particle;
            if (batch.particle_count > 0)
            {
                out.particle_batches.push_back(batch);
            }
        }
    }
}
