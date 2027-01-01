#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include <DirectXMath.h>
#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "Core/Math.h"
#include "RenderPipeline/RenderScene.h"
#include "Runtime/ParticleExtract.h"
#include "Runtime/ParticleShapeGizmoExtract.h"
#include "Runtime/RenderExtractSystem.h"
#include "Scene/ParticleSceneTestHelpers.h"
#include "Scene/Particles/ParticleRandom.h"
#include "Scene/Particles/ParticleShape.h"
#include "Scene/Particles/ParticleSystemRenderer.h"
#include "Scene/Physics/PhysicsTestScene.h"
#include "Scene/TransformSystem.h"

// 選んだ Particle System の、粒の出る形の線。
namespace
{
    using namespace SDEngine;
    using Scene::ParticleShapeType;
    using Scene::ParticleSystem;
    using SDEngine::Tests::ParticleFixture;
    using SDEngine::Tests::TestGuid;

    constexpr int SAMPLE_COUNT = 20000;
    constexpr float TOLERANCE = 0.001f;
    constexpr ParticleShapeType SHAPES[] = {ParticleShapeType::Cone,   ParticleShapeType::Circle,
                                            ParticleShapeType::Sphere, ParticleShapeType::Hemisphere,
                                            ParticleShapeType::Box,    ParticleShapeType::Edge};

    struct Box
    {
        std::array<float, 3> low{FLT_MAX, FLT_MAX, FLT_MAX};
        std::array<float, 3> high{-FLT_MAX, -FLT_MAX, -FLT_MAX};

        void Add(const Float3& point)
        {
            const std::array<float, 3> values = {point.x, point.y, point.z};
            for (size_t axis = 0; axis < 3; ++axis)
            {
                this->low[axis] = std::min(this->low[axis], values[axis]);
                this->high[axis] = std::max(this->high[axis], values[axis]);
            }
        }
    };

    void CheckContains(const Box& lines, const Box& particles)
    {
        for (size_t axis = 0; axis < 3; ++axis)
        {
            CAPTURE(axis);
            CHECK(lines.low[axis] - TOLERANCE <= particles.low[axis]);
            CHECK(lines.high[axis] + TOLERANCE >= particles.high[axis]);
        }
    }

    void CheckNotTooLarge(const Box& lines, const Box& particles)
    {
        for (size_t axis = 0; axis < 3; ++axis)
        {
            CAPTURE(axis);
            const float margin = (particles.high[axis] - particles.low[axis]) * 0.05f + 0.01f;
            CHECK(lines.low[axis] >= particles.low[axis] - margin);
            CHECK(lines.high[axis] <= particles.high[axis] + margin);
        }
    }

    ParticleSystem MakeShape(ParticleShapeType type)
    {
        ParticleSystem system;
        system.shape_type = type;
        return system;
    }

    std::array<ParticleSystem, 8> MakeSettings(ParticleShapeType type)
    {
        std::array<ParticleSystem, 8> settings;
        settings.fill(MakeShape(type));
        settings[1].shape_arc = 45.0f;
        settings[2].shape_radius_thickness = 0.5f;
        settings[3].shape_arc = 45.0f;
        settings[3].shape_radius_thickness = 0.5f;
        settings[4].shape_angle = 0.0f;
        settings[5].shape_angle = 90.0f;
        settings[6].shape_scale = {2.0f, 0.5f, 3.0f};
        settings[6].shape_position = {1.0f, 2.0f, 3.0f};
        settings[7] = settings[6];
        settings[7].shape_arc = 45.0f;
        settings[7].shape_radius_thickness = 0.5f;
        settings[7].shape_angle = 90.0f;
        return settings;
    }

    std::vector<Float3> GetLines(const ParticleSystem& system)
    {
        std::vector<Float3> points;
        AppendParticleShapeLines(system, points);
        return points;
    }

    Box GetParticleBox(const ParticleSystem& system)
    {
        Scene::ParticleRandom random(1, Scene::ParticleRandomItem::Shape);
        Box box;
        for (int index = 0; index < SAMPLE_COUNT; ++index)
        {
            const Vector3 position = Scene::SampleParticleShape(system, random).position;
            box.Add({position.x, position.y, position.z});
        }
        return box;
    }

    // Cone は、粒の出る面の線だけを見る。先の線は、粒の向きを示すもので、粒の出る位置ではないため。
    Box GetEmittingLineBox(const ParticleSystem& system)
    {
        ParticleSystem unplaced = system;
        unplaced.shape_scale = {1.0f, 1.0f, 1.0f};
        unplaced.shape_rotation = {};
        unplaced.shape_position = {};
        const std::vector<Float3> flat = GetLines(unplaced);
        const std::vector<Float3> points = GetLines(system);
        REQUIRE(flat.size() == points.size());
        Box box;
        for (size_t index = 0; index + 1 < points.size(); index += 2)
        {
            if (system.shape_type != ParticleShapeType::Cone || (flat[index].z == 0.0f && flat[index + 1].z == 0.0f))
            {
                box.Add(points[index]);
                box.Add(points[index + 1]);
            }
        }
        return box;
    }

    std::vector<RenderPipeline::ColliderGizmoInput> Collect(Scene::Scene& scene, std::span<const Guid> selection)
    {
        std::vector<RenderPipeline::ColliderGizmoInput> out;
        ParticleShapeGizmoExtract gizmos;
        gizmos.Extract(scene, selection, out);
        return out;
    }

    // RenderExtractContext を、テストの前とあとで空にする。
    struct ExtractContextGuard
    {
        ExtractContextGuard()
        {
            Reset();
        }
        ~ExtractContextGuard()
        {
            Reset();
        }
        ExtractContextGuard(const ExtractContextGuard&) = delete;
        ExtractContextGuard& operator=(const ExtractContextGuard&) = delete;

        static void Reset()
        {
            auto& context = GetRenderExtractContext();
            context.models = nullptr;
            context.volume_profiles = nullptr;
            context.selection.clear();
            context.scene = {};
        }
    };
}

TEST_CASE("ParticleShapeGizmo: lines contain the particles")
{
    for (const ParticleShapeType type : SHAPES)
    {
        CAPTURE(static_cast<int>(type));
        const std::array<ParticleSystem, 8> settings = MakeSettings(type);
        for (size_t index = 0; index < settings.size(); ++index)
        {
            CAPTURE(index);
            Box lines;
            for (const Float3& point : GetLines(settings[index]))
            {
                lines.Add(point);
            }
            CheckContains(lines, GetParticleBox(settings[index]));
        }
    }
}

TEST_CASE("ParticleShapeGizmo: the lines are not too large")
{
    for (const ParticleShapeType type : SHAPES)
    {
        CAPTURE(static_cast<int>(type));
        const std::array<ParticleSystem, 8> settings = MakeSettings(type);
        for (size_t index = 0; index < settings.size(); ++index)
        {
            CAPTURE(index);
            // この 2 つの形の円は、Arc によらず 1 周を描く。
            const bool is_round = type == ParticleShapeType::Sphere || type == ParticleShapeType::Hemisphere;
            if (is_round && settings[index].shape_arc < 360.0f)
            {
                continue;
            }
            CHECK_FALSE(GetLines(settings[index]).empty());
            CheckNotTooLarge(GetEmittingLineBox(settings[index]), GetParticleBox(settings[index]));
        }
    }
}

TEST_CASE("ParticleShapeGizmo: points of each shape")
{
    const std::pair<ParticleShapeType, size_t> expected[] = {
        {ParticleShapeType::Cone, 132},       {ParticleShapeType::Circle, 64}, {ParticleShapeType::Sphere, 192},
        {ParticleShapeType::Hemisphere, 128}, {ParticleShapeType::Box, 12},    {ParticleShapeType::Edge, 1}};
    for (const auto& [type, line_count] : expected)
    {
        CAPTURE(static_cast<int>(type));
        CHECK(GetLines(MakeShape(type)).size() == line_count * 2);
    }

    size_t end_points = 0;
    for (const Float3& point : GetLines(MakeShape(ParticleShapeType::Cone)))
    {
        if (point.z != 0.0f)
        {
            ++end_points;
            CHECK(std::abs(point.z - 5.0f) <= TOLERANCE);
            CHECK(std::abs(std::hypot(point.x, point.y) - 3.3315f) <= TOLERANCE);
        }
    }
    // 弧の 64 本の両端と、つなぐ線 4 本の片方の端。
    CHECK(end_points == 132);
}

TEST_CASE("ParticleShapeGizmo: partial arc and thickness")
{
    struct Case
    {
        float arc;
        float thickness;
        size_t cone_lines;
        size_t circle_lines;
        size_t end_arc_lines;
    };
    for (const Case& item :
         {Case{270.0f, 0.5f, 150, 98, 48}, Case{90.0f, 1.0f, 36, 18, 16}, Case{100.0f, 1.0f, 40, 20, 18}})
    {
        CAPTURE(item.arc);
        for (const bool is_cone : {true, false})
        {
            CAPTURE(is_cone);
            ParticleSystem system = MakeShape(is_cone ? ParticleShapeType::Cone : ParticleShapeType::Circle);
            system.shape_arc = item.arc;
            system.shape_radius_thickness = item.thickness;
            const std::vector<Float3> points = GetLines(system);
            REQUIRE(points.size() == (is_cone ? item.cone_lines : item.circle_lines) * 2);
            size_t end_arc_lines = 0;
            size_t inner_arc_lines = 0;
            for (size_t index = 0; index < points.size(); index += 2)
            {
                const Float3& a = points[index];
                const Float3& b = points[index + 1];
                end_arc_lines += a.z > 4.0f && b.z > 4.0f ? 1 : 0;
                if (a.z == 0.0f && b.z == 0.0f && std::abs(std::hypot(a.x, a.y) - 0.7071f) <= TOLERANCE &&
                    std::abs(std::hypot(b.x, b.y) - 0.7071f) <= TOLERANCE)
                {
                    ++inner_arc_lines;
                }
            }
            CHECK(end_arc_lines == (is_cone ? item.end_arc_lines : 0));
            CHECK(inner_arc_lines == (item.thickness < 1.0f ? 48 : 0));
        }
    }
}

TEST_CASE("ParticleShapeGizmo: broken or too large points draw nothing")
{
    ParticleFixture fixture;
    Scene::Entity broken = fixture.Add(1, MakeShape(ParticleShapeType::Sphere));
    const Scene::Entity healthy = fixture.Add(2, MakeShape(ParticleShapeType::Sphere));
    const std::array<Guid, 2> selection = {broken.GetGuid(), healthy.GetGuid()};
    const auto check_only_healthy = [&]() {
        const auto inputs = Collect(fixture.scene, selection);
        REQUIRE(inputs.size() == 1);
        REQUIRE(inputs[0].line_points);
        CHECK(inputs[0].line_points->size() == 384);
        // 壊れた値を含む点が残っていない。
        CHECK(std::ranges::all_of(*inputs[0].line_points, [](const Float3& point) {
            return std::abs(point.x) <= 1.001f && std::abs(point.y) <= 1.001f && std::abs(point.z) <= 1.001f;
        }));
    };
    const auto check_restored = [&]() {
        broken.Get<Scene::Transform>() = {};
        broken.Get<ParticleSystem>() = MakeShape(ParticleShapeType::Sphere);
        CHECK(Collect(fixture.scene, selection).size() == 2);
    };
    check_restored();

    constexpr float POSITIVE_INFINITY = std::numeric_limits<float>::infinity();
    for (float Vector3::* const axis : {&Vector3::x, &Vector3::y, &Vector3::z})
    {
        for (const float value : {std::numeric_limits<float>::quiet_NaN(), POSITIVE_INFINITY, -POSITIVE_INFINITY})
        {
            CAPTURE(value);
            broken.Get<Scene::Transform>().local_position.*axis = value;
            check_only_healthy();
            check_restored();
        }
    }

    broken.Get<Scene::Transform>().local_position.x = 2.0e9f;
    check_only_healthy();
    check_restored();

    broken.Get<ParticleSystem>().shape_radius = 2.0e9f;
    check_only_healthy();
    check_restored();

    broken.Get<ParticleSystem>().shape_radius = 3.0e38f;
    broken.Get<ParticleSystem>().shape_scale = {2.0f, 2.0f, 2.0f};
    check_only_healthy();
    check_restored();

    broken.Get<ParticleSystem>().shape_radius = 5.0e8f;
    CHECK(Collect(fixture.scene, selection).size() == 2);
}

TEST_CASE("ParticleShapeGizmo: world position")
{
    const auto rotation = [](float x, float y, float z) {
        return DirectX::XMQuaternionRotationRollPitchYaw(DirectX::XMConvertToRadians(x), DirectX::XMConvertToRadians(y),
                                                         DirectX::XMConvertToRadians(z));
    };
    const DirectX::XMVECTOR entity_rotation = rotation(20.0f, 30.0f, 10.0f);
    const DirectX::XMVECTOR shape_rotation = rotation(30.0f, 40.0f, 50.0f);
    DirectX::XMFLOAT4 stored;
    DirectX::XMStoreFloat4(&stored, entity_rotation);
    const AssetRef material = {.guid = *Guid::Parse("7b0200000000000000000000000002a5"), .file_id = 2100000};

    for (const Scene::ParticleSimulationSpace space :
         {Scene::ParticleSimulationSpace::Local, Scene::ParticleSimulationSpace::World})
    {
        for (const Scene::ParticleScalingMode mode :
             {Scene::ParticleScalingMode::Hierarchy, Scene::ParticleScalingMode::Local,
              Scene::ParticleScalingMode::Shape})
        {
            CAPTURE(static_cast<int>(space));
            CAPTURE(static_cast<int>(mode));
            ParticleFixture fixture;
            Scene::Entity parent = *fixture.scene.CreateEntity(TestGuid(2));
            parent.Add(Scene::Transform{.local_scale = {3.0f, 3.0f, 3.0f}});
            ParticleSystem system = Tests::MakeSystem();
            system.simulation_space = space;
            system.scaling_mode = mode;
            system.shape_enabled = true;
            system.shape_type = ParticleShapeType::Box;
            system.shape_rotation = {30.0f, 40.0f, 50.0f};
            system.rate_over_time = Tests::MakeConstant(0.0f);
            system.bursts.push_back(Tests::MakeBurst(0.0f, static_cast<float>(SAMPLE_COUNT)));
            system.max_particles = SAMPLE_COUNT;
            Scene::Entity entity = fixture.Add(1, system,
                                               {.local_position = {1.0f, 2.0f, 3.0f},
                                                .local_rotation = {stored.x, stored.y, stored.z, stored.w},
                                                .local_scale = {2.0f, 0.5f, 3.0f}});
            REQUIRE(fixture.scene.SetParent(entity, parent, 0).has_value());
            entity.Add(Scene::ParticleSystemRenderer{.material = material});
            fixture.RunFrames(2);

            const std::array<Guid, 1> selection = {entity.GetGuid()};
            const auto inputs = Collect(fixture.scene, selection);
            RenderPipeline::RenderScene out;
            ExtractParticles(fixture.scene, out);
            REQUIRE(out.particles.size() == static_cast<size_t>(SAMPLE_COUNT));
            REQUIRE(inputs.size() == 1);
            CHECK(inputs[0].shape == RenderPipeline::ColliderGizmoShape::Mesh);
            CHECK(inputs[0].position.x == 0.0f);
            REQUIRE(inputs[0].line_points);
            REQUIRE(inputs[0].line_points->size() == 24);

            const DirectX::XMVECTOR scale = mode == Scene::ParticleScalingMode::Local
                                                ? DirectX::XMVectorSet(2.0f, 0.5f, 3.0f, 1.0f)
                                                : DirectX::XMVectorSet(6.0f, 1.5f, 9.0f, 1.0f);
            // 世界の位置を、形の軸の位置に戻す。
            const auto to_shape = [&](const Float3& point) {
                DirectX::XMVECTOR value = DirectX::XMVectorSet(point.x - 3.0f, point.y - 6.0f, point.z - 9.0f, 0.0f);
                value = DirectX::XMVectorDivide(DirectX::XMVector3InverseRotate(value, entity_rotation), scale);
                DirectX::XMFLOAT3 result;
                DirectX::XMStoreFloat3(&result, DirectX::XMVector3InverseRotate(value, shape_rotation));
                return Float3{result.x, result.y, result.z};
            };
            Box lines;
            for (const Float3& point : *inputs[0].line_points)
            {
                lines.Add(to_shape(point));
            }
            Box particles;
            for (const RenderPipeline::ParticleDrawData& particle : out.particles)
            {
                particles.Add(to_shape({particle.position.x, particle.position.y, particle.position.z}));
            }
            CheckContains(lines, particles);
            CheckNotTooLarge(lines, particles);
        }
    }
}

TEST_CASE("ParticleShapeGizmo: selected and enabled only")
{
    ParticleFixture fixture;
    Scene::Entity parent = *fixture.scene.CreateEntity(TestGuid(2));
    parent.Add(Scene::Transform{});
    Scene::Entity entity = fixture.Add(1, MakeShape(ParticleShapeType::Cone));
    REQUIRE(fixture.scene.SetParent(entity, parent, 0).has_value());
    const std::array<Guid, 1> selection = {entity.GetGuid()};
    const auto count = [&]() { return Collect(fixture.scene, selection).size(); };
    CHECK(count() == 1);

    CHECK(Collect(fixture.scene, {}).empty());
    // 部品が無く、子だけが部品を持つエンティティ。
    CHECK(Collect(fixture.scene, std::array<Guid, 1>{parent.GetGuid()}).empty());
    CHECK(Collect(fixture.scene, std::array<Guid, 1>{TestGuid(99)}).empty());

    entity.Get<ParticleSystem>().enabled = false;
    CHECK(count() == 0);
    entity.Get<ParticleSystem>().enabled = true;

    Tests::SetActive(parent, false);
    CHECK(count() == 0);
    Tests::SetActive(parent, true);

    entity.Get<ParticleSystem>().shape_enabled = false;
    CHECK(count() == 0);
    CHECK(GetLines(entity.Read<ParticleSystem>()).empty());
    entity.Get<ParticleSystem>().shape_enabled = true;
    CHECK(count() == 1);

    // 前に集めた線が、残らない。
    ParticleShapeGizmoExtract gizmos;
    std::vector<RenderPipeline::ColliderGizmoInput> out;
    gizmos.Extract(fixture.scene, selection, out);
    CHECK(out.size() == 1);
    gizmos.Extract(fixture.scene, {}, out);
    CHECK(out.empty());
}

TEST_CASE("ParticleShapeGizmo: edit and play")
{
    const ExtractContextGuard guard;
    Tests::PhysicsTestScene scene;
    Scene::Entity entity = scene.Create("Entity", {0.0f, 0.0f, 0.0f});
    entity.Add(MakeShape(ParticleShapeType::Circle));
    GetRenderExtractContext().selection = {entity.GetGuid()};
    const auto get_radius = []() {
        const auto& shapes = GetRenderExtractContext().scene.particle_shapes;
        REQUIRE(shapes.size() == 1);
        REQUIRE(shapes[0].line_points);
        REQUIRE_FALSE(shapes[0].line_points->empty());
        const Float3& point = shapes[0].line_points->front();
        return std::hypot(point.x, point.y);
    };
    const auto run_stopped = [&]() {
        scene.GetRunner().Run(scene.GetScene(), Scene::FrameAdvance{.run_play_only = false},
                              Tests::PHYSICS_STEP_SECONDS);
    };

    run_stopped();
    CHECK(get_radius() == doctest::Approx(1.0f));
    entity.Get<ParticleSystem>().shape_radius = 2.0f;
    run_stopped();
    CHECK(get_radius() == doctest::Approx(2.0f));

    GetRenderExtractContext().scene.particle_shapes.clear();
    scene.Step();
    CHECK(get_radius() == doctest::Approx(2.0f));
}

TEST_CASE("ParticleShapeGizmo: no allocation in steady state")
{
    const ExtractContextGuard guard;
    Tests::PhysicsTestScene scene;
    for (int32_t index = 0; index < 3; ++index)
    {
        Scene::Entity entity = scene.Create("Entity", {static_cast<float>(index) * 2.0f, 0.0f, 0.0f});
        entity.Add(MakeShape(SHAPES[index]));
        GetRenderExtractContext().selection.push_back(entity.GetGuid());
    }
    RenderExtractSystem system;
    const auto run = [&](int32_t frames) {
        for (int32_t frame = 0; frame < frames; ++frame)
        {
            Scene::UpdateTransforms(scene.GetScene());
            Scene::SystemContext context{scene.GetScene(), {}};
            system.Update(context);
        }
    };
    run(60);

    const uint64_t before = Tests::GetThreadAllocationCount();
    run(100);
    const uint64_t after = Tests::GetThreadAllocationCount();

    CHECK(after == before);
    CHECK(GetRenderExtractContext().scene.particle_shapes.size() == 3);
}
