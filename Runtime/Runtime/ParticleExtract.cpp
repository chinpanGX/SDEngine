#include "Runtime/ParticleExtract.h"

#include <cmath>
#include <cstdint>
#include <optional>

#include "Runtime/ModelLibrary.h"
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

        static_assert(static_cast<int32_t>(RenderPipeline::ParticleRenderMode::Billboard) ==
                      static_cast<int32_t>(Scene::ParticleRenderMode::Billboard));
        static_assert(static_cast<int32_t>(RenderPipeline::ParticleRenderMode::Stretch) ==
                      static_cast<int32_t>(Scene::ParticleRenderMode::Stretch));
        static_assert(static_cast<int32_t>(RenderPipeline::ParticleRenderMode::HorizontalBillboard) ==
                      static_cast<int32_t>(Scene::ParticleRenderMode::HorizontalBillboard));
        static_assert(static_cast<int32_t>(RenderPipeline::ParticleRenderMode::VerticalBillboard) ==
                      static_cast<int32_t>(Scene::ParticleRenderMode::VerticalBillboard));
        static_assert(static_cast<int32_t>(RenderPipeline::ParticleRenderMode::Mesh) ==
                      static_cast<int32_t>(Scene::ParticleRenderMode::Mesh));
        static_assert(static_cast<int32_t>(RenderPipeline::ParticleRenderAlignment::View) ==
                      static_cast<int32_t>(Scene::ParticleRenderAlignment::View));
        static_assert(static_cast<int32_t>(RenderPipeline::ParticleRenderAlignment::World) ==
                      static_cast<int32_t>(Scene::ParticleRenderAlignment::World));
        static_assert(static_cast<int32_t>(RenderPipeline::ParticleRenderAlignment::Local) ==
                      static_cast<int32_t>(Scene::ParticleRenderAlignment::Local));
        static_assert(static_cast<int32_t>(RenderPipeline::ParticleRenderAlignment::Facing) ==
                      static_cast<int32_t>(Scene::ParticleRenderAlignment::Facing));
        static_assert(static_cast<int32_t>(RenderPipeline::ParticleRenderAlignment::Velocity) ==
                      static_cast<int32_t>(Scene::ParticleRenderAlignment::Velocity));

        // ファイルとスクリプトは、番号の外の値を書ける。そのときは、既定の描き方にする。
        [[nodiscard]] RenderPipeline::ParticleRenderMode ToRenderMode(Scene::ParticleRenderMode mode) noexcept
        {
            return mode >= Scene::ParticleRenderMode::Billboard && mode <= Scene::ParticleRenderMode::Mesh
                       ? static_cast<RenderPipeline::ParticleRenderMode>(mode)
                       : RenderPipeline::ParticleRenderMode::Billboard;
        }

        [[nodiscard]] RenderPipeline::ParticleRenderAlignment ToRenderAlignment(
            Scene::ParticleRenderAlignment alignment) noexcept
        {
            return alignment >= Scene::ParticleRenderAlignment::View &&
                           alignment <= Scene::ParticleRenderAlignment::Velocity
                       ? static_cast<RenderPipeline::ParticleRenderAlignment>(alignment)
                       : RenderPipeline::ParticleRenderAlignment::View;
        }

        // 平行移動を除いて、行列を掛ける。
        [[nodiscard]] Vector3 TransformDirection(const Vector3& value, const Matrix4x4& matrix) noexcept
        {
            return {value.x * matrix.m[0][0] + value.y * matrix.m[1][0] + value.z * matrix.m[2][0],
                    value.x * matrix.m[0][1] + value.y * matrix.m[1][1] + value.z * matrix.m[2][1],
                    value.x * matrix.m[0][2] + value.y * matrix.m[1][2] + value.z * matrix.m[2][2]};
        }

        // スクリプトは、有限でない値の粒を書ける。GPU に渡すと、四角が画面の全部に広がることがある。
        [[nodiscard]] bool IsDrawable(const RenderPipeline::ParticleDrawData& data, float lifetime) noexcept
        {
            return std::isfinite(data.position.x) && std::isfinite(data.position.y) && std::isfinite(data.position.z) &&
                   std::isfinite(data.width) && std::isfinite(data.height) && std::isfinite(data.color.r) &&
                   std::isfinite(data.color.g) && std::isfinite(data.color.b) && std::isfinite(data.color.a) &&
                   std::isfinite(data.rotation) && std::isfinite(data.age) && std::isfinite(data.rotation_axis.x) &&
                   std::isfinite(data.rotation_axis.y) && std::isfinite(data.rotation_axis.z) && !std::isnan(lifetime);
        }
    }

    void ExtractParticles(Scene::Scene& scene, RenderPipeline::RenderScene& out, ModelLibrary* models)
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
            const RenderPipeline::ParticleRenderMode render_mode = ToRenderMode(renderer.render_mode);
            std::optional<ResolvedMesh> mesh;
            if (render_mode == RenderPipeline::ParticleRenderMode::Mesh)
            {
                mesh = models == nullptr ? std::nullopt : models->FindMesh(renderer.mesh);
                if (!mesh)
                {
                    continue;
                }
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
            batch.render_mode = render_mode;
            batch.render_alignment = ToRenderAlignment(renderer.render_alignment);
            batch.speed_scale = Scene::LimitParticleValue(renderer.speed_scale, Scene::PARTICLE_SPEED_SCALE);
            batch.length_scale = Scene::LimitParticleValue(renderer.length_scale, Scene::PARTICLE_LENGTH_SCALE);
            batch.world = world;
            batch.size_scale = instance.size_scale;
            if (mesh)
            {
                batch.model = mesh->model;
                batch.mesh = mesh->mesh;
            }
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
                data.velocity = {particle.velocity.x + particle.added_velocity.x,
                                 particle.velocity.y + particle.added_velocity.y,
                                 particle.velocity.z + particle.added_velocity.z};
                if (is_local)
                {
                    const float x = particle.position.x * instance.position_scale.x;
                    const float y = particle.position.y * instance.position_scale.y;
                    const float z = particle.position.z * instance.position_scale.z;
                    data.position = {x * world.m[0][0] + y * world.m[1][0] + z * world.m[2][0] + world.m[3][0],
                                     x * world.m[0][1] + y * world.m[1][1] + z * world.m[2][1] + world.m[3][1],
                                     x * world.m[0][2] + y * world.m[1][2] + z * world.m[2][2] + world.m[3][2]};
                    data.velocity = TransformDirection({data.velocity.x * instance.position_scale.x,
                                                        data.velocity.y * instance.position_scale.y,
                                                        data.velocity.z * instance.position_scale.z},
                                                       world);
                }
                const float size = Scene::GetParticleSize(system, particle);
                data.size = size;
                data.rotation_axis = particle.rotation_axis;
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
