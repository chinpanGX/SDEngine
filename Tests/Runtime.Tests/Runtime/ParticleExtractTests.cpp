#include <cmath>
#include <limits>
#include <vector>

#include <doctest/doctest.h>

#include "Core/SrgbConversion.h"
#include "RenderPipeline/RenderScene.h"
#include "Runtime/ParticleExtract.h"
#include "Scene/ParticleSceneTestHelpers.h"
#include "Scene/Particles/ParticleControl.h"
#include "Scene/Particles/ParticleSystemRenderer.h"

namespace
{
    using namespace SDEngine;
    using SDEngine::Tests::MakeBurst;
    using SDEngine::Tests::MakeConstant;
    using SDEngine::Tests::ParticleFixture;

    constexpr float TOLERANCE = 0.001f;
    const AssetRef MATERIAL = {.guid = *Guid::Parse("7b0200000000000000000000000002a5"), .file_id = 2100000};
    // Y に 90 度。
    constexpr Quaternion TURNED = {0.0f, 0.70710678f, 0.0f, 0.70710678f};

    // 0 秒に、粒を 1 つだけ出す。
    Scene::ParticleSystem MakeOneParticle()
    {
        Scene::ParticleSystem system = Tests::MakeSystem();
        system.rate_over_time = MakeConstant(0.0f);
        system.bursts.push_back(MakeBurst(0.0f, 1.0f));
        return system;
    }

    Scene::ParticleSystemRenderer MakeRenderer()
    {
        return {.material = MATERIAL,
                .sort_mode = Scene::ParticleSortMode::YoungestInFront,
                .min_particle_size = 0.1f,
                .max_particle_size = 0.3f};
    }

    bool IsNear(float a, float b)
    {
        return std::abs(a - b) <= TOLERANCE;
    }
}

TEST_CASE("ParticleExtract: local and world values")
{
    for (const bool is_local : {true, false})
    {
        CAPTURE(is_local);
        ParticleFixture fixture;
        Scene::ParticleSystem system = MakeOneParticle();
        system.start_speed = MakeConstant(1.0f);
        system.start_rotation = MakeConstant(90.0f);
        // 部品の色は、リニアで持つ。sRGB の (0.5, 0.8, 0.25)。
        system.start_color.max_color = {SrgbToLinear(0.5f), SrgbToLinear(0.8f), SrgbToLinear(0.25f), 0.5f};
        system.simulation_space =
            is_local ? Scene::ParticleSimulationSpace::Local : Scene::ParticleSimulationSpace::World;
        system.scaling_mode = is_local ? Scene::ParticleScalingMode::Local : Scene::ParticleScalingMode::Shape;
        Scene::Entity entity = fixture.Add(
            1, system,
            {.local_position = {1.0f, 2.0f, 3.0f}, .local_rotation = TURNED, .local_scale = {2.0f, 2.0f, 2.0f}});
        entity.Add(MakeRenderer());
        fixture.Run(0.0f);
        fixture.Run(1.0f);

        RenderPipeline::RenderScene out;
        ExtractParticles(fixture.scene, out);
        REQUIRE(out.particle_batches.size() == 1);
        REQUIRE(out.particles.size() == 1);
        const RenderPipeline::ParticleBatch& batch = out.particle_batches[0];
        CHECK(batch.first_particle == 0);
        CHECK(batch.particle_count == 1);
        CHECK(batch.material == MATERIAL);
        CHECK(batch.sort_mode == RenderPipeline::ParticleSortMode::YoungestInFront);
        CHECK(batch.min_screen_size == 0.1f);
        CHECK(batch.max_screen_size == 0.3f);
        CHECK(IsNear(batch.center.x, 1.0f));
        CHECK(IsNear(batch.center.y, 2.0f));
        CHECK(IsNear(batch.center.z, 3.0f));
        const RenderPipeline::ParticleDrawData& particle = out.particles[0];
        // Local は、粒の位置に拡大を 1 回だけ掛けてから、位置と回転を掛ける。World は、そのまま。
        CHECK(IsNear(particle.position.x, is_local ? 3.0f : 2.0f));
        CHECK(IsNear(particle.position.y, 2.0f));
        CHECK(IsNear(particle.position.z, 3.0f));
        CHECK(IsNear(particle.color.r, 0.2140f));
        CHECK(IsNear(particle.color.g, 0.6038f));
        CHECK(IsNear(particle.color.b, 0.0509f));
        CHECK(IsNear(particle.color.a, 0.5f));
        CHECK(IsNear(particle.rotation, 1.5707964f));
        CHECK(IsNear(particle.age, 1.0f));
        CHECK(particle.frame == 0.0f);
    }
}

TEST_CASE("ParticleExtract: width and height use the scale")
{
    for (const Scene::ParticleScalingMode mode :
         {Scene::ParticleScalingMode::Hierarchy, Scene::ParticleScalingMode::Local, Scene::ParticleScalingMode::Shape})
    {
        for (const bool is_local : {true, false})
        {
            for (const bool is_turned : {false, true})
            {
                CAPTURE(static_cast<int>(mode));
                CAPTURE(is_local);
                CAPTURE(is_turned);
                ParticleFixture fixture;
                Scene::ParticleSystem system = MakeOneParticle();
                system.scaling_mode = mode;
                system.simulation_space =
                    is_local ? Scene::ParticleSimulationSpace::Local : Scene::ParticleSimulationSpace::World;
                Scene::Entity entity = fixture.Add(
                    1, system,
                    {.local_rotation = is_turned ? TURNED : Quaternion{}, .local_scale = {2.0f, 3.0f, 4.0f}});
                entity.Add(MakeRenderer());
                fixture.RunFrames(2);
                RenderPipeline::RenderScene out;
                ExtractParticles(fixture.scene, out);
                REQUIRE(out.particles.size() == 1);
                const bool is_shape = mode == Scene::ParticleScalingMode::Shape;
                CHECK(IsNear(out.particles[0].width, is_shape ? 1.0f : 2.0f));
                CHECK(IsNear(out.particles[0].height, is_shape ? 1.0f : 3.0f));
            }
        }
    }
}

TEST_CASE("ParticleExtract: disabled parts are skipped")
{
    ParticleFixture fixture;
    Scene::Entity control = fixture.Add(1, MakeOneParticle());
    Scene::Entity disabled_system = fixture.Add(2, MakeOneParticle());
    Scene::Entity disabled_renderer = fixture.Add(3, MakeOneParticle());
    Scene::Entity inactive = fixture.Add(4, MakeOneParticle());
    Scene::Entity no_material = fixture.Add(5, MakeOneParticle());
    Scene::Entity no_renderer = fixture.Add(6, MakeOneParticle());
    for (Scene::Entity entity : {control, disabled_system, disabled_renderer, inactive, no_material})
    {
        entity.Add(MakeRenderer());
    }
    fixture.RunFrames(2);
    REQUIRE(fixture.Particles(no_renderer).size() == 1);
    {
        RenderPipeline::RenderScene out;
        ExtractParticles(fixture.scene, out);
        CHECK(out.particle_batches.size() == 5);
    }
    disabled_system.Get<Scene::ParticleSystem>().enabled = false;
    disabled_renderer.Get<Scene::ParticleSystemRenderer>().enabled = false;
    Tests::SetActive(inactive, false);
    no_material.Get<Scene::ParticleSystemRenderer>().material = AssetRef{};
    RenderPipeline::RenderScene out;
    ExtractParticles(fixture.scene, out);
    REQUIRE(out.particle_batches.size() == 1);
    CHECK(out.particles.size() == 1);
    CHECK(out.particle_batches[0].first_particle == 0);
}

TEST_CASE("ParticleExtract: a scene without particles")
{
    ParticleFixture fixture;
    RenderPipeline::RenderScene out;
    ExtractParticles(fixture.scene, out);
    CHECK(out.particles.empty());
    CHECK(out.particle_batches.empty());
}

TEST_CASE("ParticleExtract: the texture sheet")
{
    for (const bool is_enabled : {true, false})
    {
        CAPTURE(is_enabled);
        ParticleFixture fixture;
        Scene::ParticleSystem system = MakeOneParticle();
        system.start_lifetime = MakeConstant(1.0f);
        system.texture_sheet_animation_enabled = is_enabled;
        system.texture_sheet_tiles_x = 4;
        system.texture_sheet_tiles_y = 2;
        Scene::Entity entity = fixture.Add(1, system);
        entity.Add(MakeRenderer());
        // 粒の年齢を 0.52 秒にする。
        fixture.RunFrames(26);
        RenderPipeline::RenderScene out;
        ExtractParticles(fixture.scene, out);
        REQUIRE(out.particle_batches.size() == 1);
        REQUIRE(out.particles.size() == 1);
        CHECK(IsNear(out.particles[0].age, 0.52f));
        CHECK(out.particles[0].frame == (is_enabled ? 4.0f : 0.0f));
        CHECK(out.particle_batches[0].sheet_columns == (is_enabled ? 4u : 1u));
        CHECK(out.particle_batches[0].sheet_rows == (is_enabled ? 2u : 1u));
    }
}

TEST_CASE("ParticleExtract: invalid texture sheet tiles")
{
    struct Case
    {
        int32_t tiles_x;
        int32_t tiles_y;
        uint32_t columns;
        uint32_t rows;
    };
    for (const Case& item : {Case{0, -1, 1, 1}, Case{1000, 2, 511, 2}, Case{2, 1000, 2, 511}})
    {
        CAPTURE(item.tiles_x);
        CAPTURE(item.tiles_y);
        ParticleFixture fixture;
        Scene::ParticleSystem system = MakeOneParticle();
        system.texture_sheet_animation_enabled = true;
        system.texture_sheet_tiles_x = item.tiles_x;
        system.texture_sheet_tiles_y = item.tiles_y;
        Scene::Entity entity = fixture.Add(1, system);
        entity.Add(MakeRenderer());
        fixture.RunFrames(2);
        RenderPipeline::RenderScene out;
        ExtractParticles(fixture.scene, out);
        REQUIRE(out.particle_batches.size() == 1);
        CHECK(out.particle_batches[0].sheet_columns == item.columns);
        CHECK(out.particle_batches[0].sheet_rows == item.rows);
        CHECK(entity.Read<Scene::ParticleSystem>().texture_sheet_tiles_x == item.tiles_x);
        CHECK(entity.Read<Scene::ParticleSystem>().texture_sheet_tiles_y == item.tiles_y);
    }
}

TEST_CASE("ParticleExtract: invalid particles are not drawn")
{
    for (const bool is_local : {true, false})
    {
        CAPTURE(is_local);
        ParticleFixture fixture;
        Scene::ParticleSystem system = Tests::MakeSystem();
        system.rate_over_time = MakeConstant(0.0f);
        system.simulation_space =
            is_local ? Scene::ParticleSimulationSpace::Local : Scene::ParticleSimulationSpace::World;
        Scene::Entity first = fixture.Add(1, system);
        first.Add(MakeRenderer());
        Scene::Entity second = fixture.Add(2, system);
        second.Add(MakeRenderer());

        std::vector<Scene::Particle> particles = {Tests::MakeValidParticle()};
        for (const Tests::InvalidParticleCase& item : Tests::MakeInvalidParticleCases())
        {
            if (!item.is_drawn)
            {
                particles.push_back(item.particle);
            }
        }
        Scene::Particle endless = Tests::MakeValidParticle();
        endless.lifetime = std::numeric_limits<float>::infinity();
        particles.push_back(endless);
        Scene::ParticleControl control(fixture.scene, first);
        control.SetParticles(particles);
        Scene::Particle lost = Tests::MakeValidParticle();
        lost.position.x = std::numeric_limits<float>::quiet_NaN();
        Scene::ParticleControl(fixture.scene, second).SetParticles({&lost, 1});

        // 速度が有限でない粒の位置を、有限でない値にする。
        fixture.Run();
        particles.resize(control.GetParticleCount());
        REQUIRE(control.GetParticles(particles) == particles.size());
        // 寿命が 0 の粒は、次の更新で消えるので、進めたあとに足す。
        Scene::Particle ending = Tests::MakeValidParticle();
        ending.lifetime = 0.0f;
        particles.push_back(ending);
        control.SetParticles(particles);
        const size_t row_count = fixture.Count(first);
        REQUIRE(row_count == particles.size());

        RenderPipeline::RenderScene out;
        ExtractParticles(fixture.scene, out);
        REQUIRE(out.particles.size() == 3);
        for (const RenderPipeline::ParticleDrawData& particle : out.particles)
        {
            CHECK(std::isfinite(particle.position.x));
            CHECK(std::isfinite(particle.position.y));
            CHECK(std::isfinite(particle.position.z));
            CHECK(std::isfinite(particle.width));
            CHECK(std::isfinite(particle.height));
            CHECK(std::isfinite(particle.color.r));
            CHECK(std::isfinite(particle.color.g));
            CHECK(std::isfinite(particle.color.b));
            CHECK(std::isfinite(particle.color.a));
            CHECK(std::isfinite(particle.rotation));
            CHECK(std::isfinite(particle.age));
            CHECK(std::isfinite(particle.frame));
        }
        REQUIRE(out.particle_batches.size() == 1);
        CHECK(out.particle_batches[0].first_particle == 0);
        CHECK(out.particle_batches[0].particle_count == 3);
        CHECK(fixture.Count(first) == row_count);
        CHECK(fixture.Count(second) == 1);
    }
}
