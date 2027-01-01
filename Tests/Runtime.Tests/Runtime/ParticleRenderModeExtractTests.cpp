#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <optional>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/AssetRegistry.h"
#include "Common/AllocationCounter.h"
#include "Common/TestFiles.h"
#include "RenderPipeline/RenderScene.h"
#include "Runtime/ModelLibrary.h"
#include "Runtime/ParticleExtract.h"
#include "Scene/ParticleSceneTestHelpers.h"
#include "Scene/Particles/ParticleRandom.h"
#include "Scene/Particles/ParticleShape.h"
#include "Scene/Particles/ParticleSystemRenderer.h"

namespace
{
    using namespace SDEngine;
    using SDEngine::Tests::MakeBurst;
    using SDEngine::Tests::MakeConstant;
    using SDEngine::Tests::ParticleFixture;

    constexpr float TOLERANCE = 0.001f;
    const AssetRef MATERIAL = {.guid = *Guid::Parse("7b0200000000000000000000000002a5"), .file_id = 2100000};
    const Guid BUILTIN_GUID = *Guid::Parse("5d3e0000000000000000000000000001");
    const AssetRef SPHERE = {.guid = BUILTIN_GUID, .file_id = 10207};
    // Y に 90 度。
    constexpr Quaternion TURNED = {0.0f, 0.70710678f, 0.0f, 0.70710678f};
    constexpr Scene::Transform MOVED = {
        .local_position = {1.0f, 2.0f, 3.0f}, .local_rotation = TURNED, .local_scale = {2.0f, 3.0f, 4.0f}};

    // 0 秒に、count 個の粒を出す。
    Scene::ParticleSystem MakeParticles(float count = 1.0f)
    {
        Scene::ParticleSystem system = Tests::MakeSystem();
        system.rate_over_time = MakeConstant(0.0f);
        system.bursts.push_back(MakeBurst(0.0f, count));
        return system;
    }

    Scene::ParticleSystemRenderer MakeRenderer(Scene::ParticleRenderMode mode, const AssetRef& mesh = {})
    {
        return {.material = MATERIAL, .render_mode = mode, .mesh = mesh};
    }

    // 組み込みのモデルを 1 番にする。番号を 0 のままにする誤りを、見つけるため。
    struct Models
    {
        Models()
        {
            const std::filesystem::path root = Tests::FindRepositoryRoot();
            this->registry.Scan(root, "Tests/Data/Placement");
            this->library.emplace(this->registry, root);
            const auto barrel =
                this->library->FindMesh({.guid = *Guid::Parse("b4a11e10000000000000000000000001"), .file_id = 4300000});
            REQUIRE(barrel.has_value());
            REQUIRE(barrel->model == 0);
        }

        Asset::AssetRegistry registry;
        std::optional<ModelLibrary> library;
    };

    void CheckNear(const Vector3& actual, const Vector3& expected, float tolerance = TOLERANCE)
    {
        CHECK(std::abs(actual.x - expected.x) <= tolerance);
        CHECK(std::abs(actual.y - expected.y) <= tolerance);
        CHECK(std::abs(actual.z - expected.z) <= tolerance);
    }
}

TEST_CASE("ParticleExtractMode: velocity and axis")
{
    for (const auto space : {Scene::ParticleSimulationSpace::Local, Scene::ParticleSimulationSpace::World})
    {
        CAPTURE(static_cast<int>(space));
        ParticleFixture fixture;
        Scene::ParticleSystem system = MakeParticles();
        system.simulation_space = space;
        system.start_speed = MakeConstant(4.0f);
        system.velocity_over_lifetime_enabled = true;
        system.velocity_over_lifetime_x = MakeConstant(1.0f);
        system.velocity_over_lifetime_y = MakeConstant(2.0f);
        system.velocity_over_lifetime_z = MakeConstant(0.0f);
        fixture.Add(1, system, MOVED).Add(MakeRenderer(Scene::ParticleRenderMode::Stretch));
        fixture.RunFrames(2);
        RenderPipeline::RenderScene out;
        ExtractParticles(fixture.scene, out);
        REQUIRE(out.particles.size() == 1);
        CheckNear(out.particles[0].velocity, {16.0f, 6.0f, -2.0f});
        CheckNear(out.particles[0].rotation_axis, {0.0f, 0.0f, 1.0f});
    }
}

TEST_CASE("ParticleExtractMode: rotation axes")
{
    for (const auto type : {Scene::ParticleShapeType::Cone, Scene::ParticleShapeType::Box})
    {
        CAPTURE(static_cast<int>(type));
        ParticleFixture fixture;
        Scene::ParticleSystem system = MakeParticles(1000.0f);
        system.shape_enabled = true;
        system.shape_type = type;
        system.shape_rotation = {20.0f, 30.0f, 0.0f};
        Scene::Entity entity = fixture.Add(1, system);
        fixture.RunFrames(2);
        const std::vector<Scene::Particle> particles = fixture.Particles(entity);
        REQUIRE(particles.size() == 1000);
        Vector3 sum;
        for (const Scene::Particle& particle : particles)
        {
            const Vector3& axis = particle.rotation_axis;
            REQUIRE(std::abs(std::hypot(axis.x, axis.y, axis.z) - 1.0f) <= 0.0001f);
            REQUIRE(axis.z == 0.0f);
            sum.x += axis.x;
            sum.y += axis.y;
            if (type == Scene::ParticleShapeType::Cone)
            {
                Scene::ParticleRandom random(particle.seed, Scene::ParticleRandomItem::Shape);
                const Vector3 direction = Scene::SampleParticleShape(system, random).direction;
                const float length = std::hypot(direction.x, direction.y);
                CheckNear(axis, {-direction.y / length, direction.x / length, 0.0f}, 0.0001f);
            }
        }
        if (type == Scene::ParticleShapeType::Box)
        {
            CHECK(std::abs(sum.x / 1000.0f) < 0.1f);
            CHECK(std::abs(sum.y / 1000.0f) < 0.1f);
        }
    }
    CheckNear(Scene::GetParticleRotationAxis(MakeParticles(), {0.0f, 0.0f, 1.0f}, 1), {0.0f, 0.0f, 1.0f});
}

TEST_CASE("ParticleExtractMode: the batch values")
{
    Models models;
    for (int32_t index = 0; index < 10; ++index)
    {
        CAPTURE(index);
        ParticleFixture fixture;
        Scene::ParticleSystem system = MakeParticles();
        system.start_size = MakeConstant(0.5f);
        Scene::ParticleSystemRenderer renderer = MakeRenderer(
            index < 5 ? static_cast<Scene::ParticleRenderMode>(index) : Scene::ParticleRenderMode::Billboard, SPHERE);
        renderer.render_alignment =
            index < 5 ? Scene::ParticleRenderAlignment::View : static_cast<Scene::ParticleRenderAlignment>(index - 5);
        renderer.speed_scale = 0.25f;
        renderer.length_scale = -3.0f;
        fixture.Add(1, system, MOVED).Add(renderer);
        fixture.RunFrames(2);
        RenderPipeline::RenderScene out;
        ExtractParticles(fixture.scene, out, &*models.library);
        REQUIRE(out.particle_batches.size() == 1);
        REQUIRE(out.particles.size() == 1);
        const RenderPipeline::ParticleBatch& batch = out.particle_batches[0];
        CHECK(static_cast<int32_t>(batch.render_mode) == (index < 5 ? index : 0));
        CHECK(static_cast<int32_t>(batch.render_alignment) == (index < 5 ? 0 : index - 5));
        CHECK(batch.speed_scale == 0.25f);
        CHECK(batch.length_scale == -3.0f);
        const auto row = [&](int number) {
            return Vector3{batch.world.m[number][0], batch.world.m[number][1], batch.world.m[number][2]};
        };
        CheckNear(row(0), {0.0f, 0.0f, -1.0f});
        CheckNear(row(1), {0.0f, 1.0f, 0.0f});
        CheckNear(row(2), {1.0f, 0.0f, 0.0f});
        CheckNear(row(3), {1.0f, 2.0f, 3.0f});
        CheckNear(batch.size_scale, {2.0f, 3.0f, 4.0f});
        CHECK(out.particles[0].size == 0.5f);
        if (batch.render_mode == RenderPipeline::ParticleRenderMode::Mesh)
        {
            CHECK(batch.model == 1);
            CHECK(batch.mesh == 1);
        }
    }
}

TEST_CASE("ParticleExtractMode: a missing mesh")
{
    Models models;
    ParticleFixture fixture;
    const std::array<AssetRef, 5> meshes = {
        SPHERE, AssetRef{}, AssetRef{.guid = *Guid::Parse("99999999999999999999999999999999"), .file_id = 4300000},
        AssetRef{.guid = BUILTIN_GUID, .file_id = 10303}, AssetRef{.guid = BUILTIN_GUID, .file_id = 777}};
    for (uint32_t index = 0; index < meshes.size(); ++index)
    {
        fixture.Add(index + 1, MakeParticles()).Add(MakeRenderer(Scene::ParticleRenderMode::Mesh, meshes[index]));
    }
    fixture.Add(6, MakeParticles()).Add(MakeRenderer(Scene::ParticleRenderMode::Billboard));
    fixture.RunFrames(2);
    RenderPipeline::RenderScene out;
    ExtractParticles(fixture.scene, out, &*models.library);
    REQUIRE(out.particle_batches.size() == 2);
    CHECK(out.particles.size() == 2);
    CHECK(out.particle_batches[0].render_mode != out.particle_batches[1].render_mode);
    for (uint32_t index = 0; index < 2; ++index)
    {
        CHECK(out.particle_batches[index].first_particle == index);
        CHECK(out.particle_batches[index].particle_count == 1);
    }
}

TEST_CASE("ParticleExtractMode: no model library")
{
    ParticleFixture fixture;
    fixture.Add(1, MakeParticles()).Add(MakeRenderer(Scene::ParticleRenderMode::Mesh, SPHERE));
    fixture.Add(2, MakeParticles()).Add(MakeRenderer(Scene::ParticleRenderMode::Billboard));
    fixture.RunFrames(2);
    RenderPipeline::RenderScene out;
    ExtractParticles(fixture.scene, out);
    REQUIRE(out.particle_batches.size() == 1);
    CHECK(out.particle_batches[0].render_mode == RenderPipeline::ParticleRenderMode::Billboard);
    CHECK(out.particles.size() == 1);
}

TEST_CASE("ParticleExtractMode: invalid values")
{
    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
    constexpr float INFINITE_VALUE = std::numeric_limits<float>::infinity();
    struct Case
    {
        int32_t number;
        float scale;
        float speed_scale;
        float length_scale;
    };
    for (const Case& item :
         {Case{-1, NOT_A_NUMBER, 0.0f, 2.0f}, Case{5, INFINITE_VALUE, 0.0f, 2.0f}, Case{5, -INFINITE_VALUE, 0.0f, 2.0f},
          Case{-1, -1000.0f, -1000.0f, -1000.0f}, Case{5, 1000.0f, 1000.0f, 1000.0f}})
    {
        CAPTURE(item.number);
        CAPTURE(item.scale);
        ParticleFixture fixture;
        Scene::ParticleSystemRenderer renderer = MakeRenderer(static_cast<Scene::ParticleRenderMode>(item.number));
        renderer.render_alignment = static_cast<Scene::ParticleRenderAlignment>(item.number);
        renderer.speed_scale = item.scale;
        renderer.length_scale = item.scale;
        Scene::Entity entity = fixture.Add(1, MakeParticles());
        entity.Add(renderer);
        fixture.RunFrames(2);
        RenderPipeline::RenderScene out;
        ExtractParticles(fixture.scene, out);
        REQUIRE(out.particle_batches.size() == 1);
        const RenderPipeline::ParticleBatch& batch = out.particle_batches[0];
        CHECK(batch.render_mode == RenderPipeline::ParticleRenderMode::Billboard);
        CHECK(batch.render_alignment == RenderPipeline::ParticleRenderAlignment::View);
        CHECK(batch.speed_scale == item.speed_scale);
        CHECK(batch.length_scale == item.length_scale);
        const Scene::ParticleSystemRenderer& kept = entity.Read<Scene::ParticleSystemRenderer>();
        CHECK(static_cast<int32_t>(kept.render_mode) == item.number);
        CHECK(static_cast<int32_t>(kept.render_alignment) == item.number);
        for (const float value : {kept.speed_scale, kept.length_scale})
        {
            CHECK((std::isnan(item.scale) ? std::isnan(value) : value == item.scale));
        }
    }
}

TEST_CASE("ParticleExtractMode: an invalid axis is not drawn")
{
    ParticleFixture fixture;
    Scene::Entity entity = fixture.Add(1, MakeParticles(2.0f));
    entity.Add(MakeRenderer(Scene::ParticleRenderMode::Billboard));
    fixture.RunFrames(2);
    std::vector<Scene::Particle> particles = fixture.Particles(entity);
    REQUIRE(particles.size() == 2);
    particles[0].rotation_axis.y = std::numeric_limits<float>::quiet_NaN();
    fixture.Row(entity)->simulation.SetParticles(particles);
    RenderPipeline::RenderScene out;
    ExtractParticles(fixture.scene, out);
    CHECK(out.particles.size() == 1);
}

TEST_CASE("ParticleExtractMode: no allocation in steady state")
{
    Models models;
    ParticleFixture fixture;
    for (uint32_t mode = 1; mode <= 4; ++mode)
    {
        fixture.Add(mode, MakeParticles(100.0f))
            .Add(MakeRenderer(static_cast<Scene::ParticleRenderMode>(mode), SPHERE));
    }
    RenderPipeline::RenderScene out;
    const auto run = [&](int frames) {
        uint64_t count = 0;
        for (int frame = 0; frame < frames; ++frame)
        {
            fixture.Run();
            out.particles.clear();
            out.particle_batches.clear();
            const uint64_t before = Tests::GetThreadAllocationCount();
            ExtractParticles(fixture.scene, out, &*models.library);
            count += Tests::GetThreadAllocationCount() - before;
        }
        return count;
    };
    (void)run(60);
    CHECK(run(100) == 0);
    CHECK(out.particle_batches.size() == 4);
    CHECK(out.particles.size() == 400);
}
