#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>
#include <utility>
#include <vector>

#include <DirectXMath.h>
#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "Core/Math.h"
#include "RenderPipeline/EditorOverlay/ColliderGizmoRenderer.h"
#include "RenderPipeline/RenderScene.h"
#include "Runtime/AudioGizmoExtract.h"
#include "Runtime/RenderExtractSystem.h"
#include "Scene/Audio/AudioListener.h"
#include "Scene/Audio/AudioSource.h"
#include "Scene/Camera.h"
#include "Scene/Light.h"
#include "Scene/LocalToWorld.h"
#include "Scene/Physics/PhysicsTestScene.h"
#include "Scene/TransformSystem.h"

// 選んだ Audio Source の距離の球と、音の部品のアイコンを集める。
namespace
{
    using namespace SDEngine;
    using SDEngine::Tests::PhysicsTestScene;

    constexpr float TOLERANCE = 0.001f;
    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
    constexpr float POSITIVE_INFINITY = std::numeric_limits<float>::infinity();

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

    Quaternion EulerDegrees(float x, float y, float z)
    {
        DirectX::XMFLOAT4 stored;
        DirectX::XMStoreFloat4(&stored, DirectX::XMQuaternionRotationRollPitchYaw(DirectX::XMConvertToRadians(x),
                                                                                  DirectX::XMConvertToRadians(y),
                                                                                  DirectX::XMConvertToRadians(z)));
        return {stored.x, stored.y, stored.z, stored.w};
    }

    Scene::AudioSource MakeSource(float min_distance, float max_distance, float spatial_blend = 1.0f)
    {
        Scene::AudioSource source;
        source.spatial_blend = spatial_blend;
        source.min_distance = min_distance;
        source.max_distance = max_distance;
        return source;
    }

    std::vector<RenderPipeline::ColliderGizmoInput> Collect(PhysicsTestScene& scene, std::span<const Guid> selection)
    {
        Scene::UpdateTransforms(scene.GetScene());
        std::vector<RenderPipeline::ColliderGizmoInput> out;
        ExtractAudioRanges(scene.GetScene(), selection, out);
        return out;
    }

    std::vector<float> CollectRadii(PhysicsTestScene& scene, std::span<const Guid> selection)
    {
        std::vector<float> radii;
        for (const RenderPipeline::ColliderGizmoInput& input : Collect(scene, selection))
        {
            CHECK(input.shape == RenderPipeline::ColliderGizmoShape::Sphere);
            radii.push_back(input.radius);
        }
        return radii;
    }

    std::vector<RenderPipeline::RenderAudioIcon> CollectIcons(PhysicsTestScene& scene)
    {
        Scene::UpdateTransforms(scene.GetScene());
        RenderPipeline::RenderScene render_scene;
        ExtractAudioIcons(scene.GetScene(), render_scene);
        return render_scene.audio_icons;
    }

    // 描く点の外接の箱。first が小さい側、second が大きい側。
    std::pair<Float3, Float3> ComputeLineBounds(const RenderPipeline::ColliderGizmoInput& input)
    {
        std::vector<Float3> points;
        RenderPipeline::AppendColliderLines(input, points);
        REQUIRE_FALSE(points.empty());
        Float3 low = points[0];
        Float3 high = points[0];
        for (const Float3& point : points)
        {
            low = {std::min(low.x, point.x), std::min(low.y, point.y), std::min(low.z, point.z)};
            high = {std::max(high.x, point.x), std::max(high.y, point.y), std::max(high.z, point.z)};
        }
        return {low, high};
    }

    // 本物の RenderExtractSystem を 1 回動かして、集めた RenderScene を返す。
    const RenderPipeline::RenderScene& RunExtract(PhysicsTestScene& scene)
    {
        Scene::UpdateTransforms(scene.GetScene());
        RenderExtractSystem system;
        Scene::SystemContext context{scene.GetScene(), {}};
        system.Update(context);
        return GetRenderExtractContext().scene;
    }
}

TEST_CASE("audio gizmo extract: spheres match the distances")
{
    PhysicsTestScene scene;
    const Scene::Entity parent =
        scene.Create("Parent", {3.0f, 2.0f, -1.0f}, EulerDegrees(0.0f, 30.0f, 0.0f), {2.0f, 2.0f, 2.0f});
    const Scene::Entity child =
        scene.CreateChild(parent, "Child", {1.0f, 0.0f, 0.0f}, EulerDegrees(20.0f, 0.0f, 40.0f), {1.0f, -0.5f, 3.0f});
    child.Add(MakeSource(1.5f, 12.0f));
    const std::array<Guid, 1> selection = {child.GetGuid()};

    const auto spheres = Collect(scene, selection);

    REQUIRE(spheres.size() == 2);
    const DirectX::XMFLOAT4X4 world = child.Read<Scene::LocalToWorld>().matrix;
    // 親の位置 + 親の回転（Y に 30 度）と拡大 2 を掛けた (1, 0, 0)。
    CHECK(world._41 == doctest::Approx(3.0f + 2.0f * std::cos(DirectX::XMConvertToRadians(30.0f))).epsilon(0.0001));
    CHECK(world._42 == doctest::Approx(2.0f));
    CHECK(world._43 == doctest::Approx(-2.0f).epsilon(0.0001));
    const std::array<float, 2> distances = {1.5f, 12.0f};
    for (size_t index = 0; index < spheres.size(); ++index)
    {
        CAPTURE(index);
        const auto [low, high] = ComputeLineBounds(spheres[index]);
        CHECK(std::abs((low.x + high.x) * 0.5f - world._41) <= TOLERANCE);
        CHECK(std::abs((low.y + high.y) * 0.5f - world._42) <= TOLERANCE);
        CHECK(std::abs((low.z + high.z) * 0.5f - world._43) <= TOLERANCE);
        CHECK(std::abs((high.x - low.x) * 0.5f - distances[index]) <= TOLERANCE);
        CHECK(std::abs((high.y - low.y) * 0.5f - distances[index]) <= TOLERANCE);
        CHECK(std::abs((high.z - low.z) * 0.5f - distances[index]) <= TOLERANCE);
    }
}

TEST_CASE("audio gizmo extract: only selected and spatial sources")
{
    PhysicsTestScene scene;
    const Scene::Entity parent = scene.Create("Parent", {0.0f, 0.0f, 0.0f});
    const Scene::Entity first = scene.CreateChild(parent, "First", {1.0f, 0.0f, 0.0f});
    first.Add(MakeSource(2.0f, 5.0f));
    const Scene::Entity second = scene.Create("Second", {4.0f, 0.0f, 0.0f});
    second.Add(MakeSource(2.0f, 5.0f));
    const std::array<Guid, 1> first_only = {first.GetGuid()};
    const std::array<Guid, 1> parent_only = {parent.GetGuid()};

    CHECK(Collect(scene, {}).empty());
    CHECK(Collect(scene, first_only).size() == 2);

    const std::array<std::pair<float, size_t>, 4> blends = {
        {{0.0f, size_t{0}}, {-1.0f, size_t{0}}, {NOT_A_NUMBER, size_t{0}}, {0.01f, size_t{2}}}};
    for (const auto& [blend, expected] : blends)
    {
        CAPTURE(blend);
        first.Get<Scene::AudioSource>().spatial_blend = blend;
        CHECK(Collect(scene, first_only).size() == expected);
    }

    first.Get<Scene::AudioSource>().spatial_blend = 1.0f;
    first.Get<Scene::AudioSource>().enabled = false;
    CHECK(Collect(scene, first_only).empty());

    first.Get<Scene::AudioSource>().enabled = true;
    parent.Get<Scene::EntityInfo>().is_active = false;
    CHECK(Collect(scene, first_only).empty());

    // 子は、選んでいないので集めない。
    parent.Get<Scene::EntityInfo>().is_active = true;
    CHECK(Collect(scene, parent_only).empty());
    CHECK(Collect(scene, first_only).size() == 2);
}

TEST_CASE("audio gizmo extract: bad distances are skipped or replaced")
{
    PhysicsTestScene scene;
    const Scene::Entity entity = scene.Create("Source", {0.0f, 0.0f, 0.0f});
    entity.Add(MakeSource(1.0f, 500.0f));
    const std::array<Guid, 1> selection = {entity.GetGuid()};
    const float above_limit = std::nextafter(1.0e9f, std::numeric_limits<float>::max());

    struct Case
    {
        float min_distance;
        float max_distance;
        std::vector<float> radii;
    };
    const std::array<Case, 7> cases = {{{0.0f, 5.0f, {5.0f}},
                                        {-1.0f, 5.0f, {5.0f}},
                                        {NOT_A_NUMBER, NOT_A_NUMBER, {1.0f, 500.0f}},
                                        {POSITIVE_INFINITY, 5.0f, {5.0f}},
                                        {2.0f, POSITIVE_INFINITY, {2.0f}},
                                        {2.0f, 1.0e9f, {2.0f, 1.0e9f}},
                                        {2.0f, above_limit, {2.0f}}}};
    const auto check_points = [&]() {
        for (const RenderPipeline::ColliderGizmoInput& input : Collect(scene, selection))
        {
            const auto [low, high] = ComputeLineBounds(input);
            for (const float value : {low.x, low.y, low.z, high.x, high.y, high.z})
            {
                CHECK(std::isfinite(value));
                CHECK(std::abs(value) <= 1.001e9f);
            }
        }
    };
    for (size_t index = 0; index < cases.size(); ++index)
    {
        CAPTURE(index);
        entity.Get<Scene::AudioSource>().min_distance = cases[index].min_distance;
        entity.Get<Scene::AudioSource>().max_distance = cases[index].max_distance;
        CHECK(CollectRadii(scene, selection) == cases[index].radii);
        check_points();
    }

    // 中心が遠いと、半径が上限より小さくても、球の端が上限を超える。
    entity.Get<Scene::Transform>().local_position = {0.0f, -5.0e8f, 0.0f};
    entity.Get<Scene::AudioSource>().min_distance = 2.0f;
    entity.Get<Scene::AudioSource>().max_distance = 6.0e8f;
    CHECK(CollectRadii(scene, selection) == std::vector<float>{2.0f});
    check_points();
}

TEST_CASE("audio gizmo extract: a broken position draws nothing")
{
    PhysicsTestScene scene;
    const Scene::Entity source = scene.Create("Source", {1.0f, 0.0f, 0.0f});
    source.Add(MakeSource(2.0f, 5.0f));
    const Scene::Entity listener = scene.Create("Listener", {-1.0f, 0.0f, 0.0f});
    listener.Add(Scene::AudioListener{});
    const std::array<Guid, 1> selection = {source.GetGuid()};

    for (const bool breaks_source : {true, false})
    {
        const Scene::Entity broken = breaks_source ? source : listener;
        const Vector3 original = broken.Read<Scene::Transform>().local_position;
        for (int32_t axis = 0; axis < 3; ++axis)
        {
            for (const float value : {NOT_A_NUMBER, POSITIVE_INFINITY, -POSITIVE_INFINITY})
            {
                CAPTURE(breaks_source);
                CAPTURE(axis);
                CAPTURE(value);
                Vector3 position = original;
                (axis == 0 ? position.x : axis == 1 ? position.y : position.z) = value;
                broken.Get<Scene::Transform>().local_position = position;

                const auto ranges = Collect(scene, selection);
                const auto icons = CollectIcons(scene);
                CHECK(ranges.size() == (breaks_source ? 0 : 2));
                REQUIRE(icons.size() == 1);
                CHECK(icons[0].kind == (breaks_source ? RenderPipeline::RenderAudioIconKind::Listener
                                                      : RenderPipeline::RenderAudioIconKind::Source));

                // 位置が有限に戻れば、次に集めたときから出る。
                broken.Get<Scene::Transform>().local_position = original;
                CHECK(Collect(scene, selection).size() == 2);
                CHECK(CollectIcons(scene).size() == 2);
            }
        }
    }
}

TEST_CASE("audio gizmo extract: icons follow the enabled components")
{
    PhysicsTestScene scene;
    const Scene::Entity parent = scene.Create("Parent", {0.0f, 0.0f, 0.0f});
    const Scene::Entity source = scene.CreateChild(parent, "Source", {1.0f, 2.0f, 3.0f});
    // 位置を見ない音にも、アイコンは出る。選択も見ない。
    source.Add(MakeSource(2.0f, 5.0f, 0.0f));
    const Scene::Entity listener = scene.Create("Listener", {-1.0f, 0.0f, 0.0f});
    listener.Add(Scene::AudioListener{});

    const auto icons = CollectIcons(scene);
    REQUIRE(icons.size() == 2);
    CHECK(icons[0].kind == RenderPipeline::RenderAudioIconKind::Source);
    CHECK(icons[0].position.x == doctest::Approx(1.0f));
    CHECK(icons[0].position.y == doctest::Approx(2.0f));
    CHECK(icons[0].position.z == doctest::Approx(3.0f));
    CHECK(icons[0].entity_index == source.GetPickId());
    CHECK(icons[0].entity_index != 0);
    CHECK(icons[1].kind == RenderPipeline::RenderAudioIconKind::Listener);
    CHECK(icons[1].position.x == doctest::Approx(-1.0f));
    CHECK(icons[1].position.y == doctest::Approx(0.0f));
    CHECK(icons[1].position.z == doctest::Approx(0.0f));
    CHECK(icons[1].entity_index == listener.GetPickId());
    CHECK(icons[1].entity_index != 0);

    source.Get<Scene::AudioSource>().enabled = false;
    const auto without_source = CollectIcons(scene);
    REQUIRE(without_source.size() == 1);
    CHECK(without_source[0].kind == RenderPipeline::RenderAudioIconKind::Listener);

    source.Get<Scene::AudioSource>().enabled = true;
    parent.Get<Scene::EntityInfo>().is_active = false;
    const auto inactive_parent = CollectIcons(scene);
    REQUIRE(inactive_parent.size() == 1);
    CHECK(inactive_parent[0].kind == RenderPipeline::RenderAudioIconKind::Listener);

    listener.Get<Scene::AudioListener>().enabled = false;
    CHECK(CollectIcons(scene).empty());
}

TEST_CASE("audio gizmo extract: one icon per entity")
{
    const ExtractContextGuard guard;

    SUBCASE("camera and listener")
    {
        PhysicsTestScene scene;
        const Scene::Entity entity = scene.Create("Entity", {0.0f, 0.0f, 0.0f});
        entity.Add(Scene::Camera{});
        entity.Add(Scene::AudioListener{});
        CHECK(RunExtract(scene).cameras.size() == 1);
        CHECK(RunExtract(scene).audio_icons.empty());

        // カメラのアイコンが出なくなれば、Audio Listener のアイコンが出る。
        entity.Get<Scene::Camera>().enabled = false;
        const RenderPipeline::RenderScene& extracted = RunExtract(scene);
        CHECK(extracted.cameras.empty());
        REQUIRE(extracted.audio_icons.size() == 1);
        CHECK(extracted.audio_icons[0].kind == RenderPipeline::RenderAudioIconKind::Listener);
        CHECK(extracted.audio_icons[0].entity_index == entity.GetPickId());
    }

    SUBCASE("camera and source")
    {
        PhysicsTestScene scene;
        const Scene::Entity entity = scene.Create("Entity", {0.0f, 0.0f, 0.0f});
        entity.Add(Scene::Camera{});
        entity.Add(MakeSource(2.0f, 5.0f));
        CHECK(RunExtract(scene).cameras.size() == 1);
        CHECK(RunExtract(scene).audio_icons.empty());
    }

    SUBCASE("light and source")
    {
        PhysicsTestScene scene;
        const Scene::Entity entity = scene.Create("Entity", {0.0f, 0.0f, 0.0f});
        entity.Add(Scene::Light{});
        entity.Add(MakeSource(2.0f, 5.0f));
        CHECK(RunExtract(scene).lights.size() == 1);
        CHECK(RunExtract(scene).audio_icons.empty());
    }

    SUBCASE("source and listener")
    {
        PhysicsTestScene scene;
        const Scene::Entity entity = scene.Create("Entity", {0.0f, 0.0f, 0.0f});
        entity.Add(MakeSource(2.0f, 5.0f));
        entity.Add(Scene::AudioListener{});
        const RenderPipeline::RenderScene& extracted = RunExtract(scene);
        REQUIRE(extracted.audio_icons.size() == 1);
        CHECK(extracted.audio_icons[0].kind == RenderPipeline::RenderAudioIconKind::Source);
        CHECK(extracted.audio_icons[0].entity_index == entity.GetPickId());
    }

    SUBCASE("another entity at the same position")
    {
        PhysicsTestScene scene;
        const Scene::Entity camera = scene.Create("Camera", {1.0f, 1.0f, 1.0f});
        camera.Add(Scene::Camera{});
        const Scene::Entity source = scene.Create("Source", {1.0f, 1.0f, 1.0f});
        source.Add(MakeSource(2.0f, 5.0f));
        const RenderPipeline::RenderScene& extracted = RunExtract(scene);
        CHECK(extracted.cameras.size() == 1);
        REQUIRE(extracted.audio_icons.size() == 1);
        CHECK(extracted.audio_icons[0].entity_index == source.GetPickId());
    }
}

TEST_CASE("audio gizmo extract: edit and play")
{
    const ExtractContextGuard guard;
    PhysicsTestScene scene;
    const Scene::Entity entity = scene.Create("Entity", {0.0f, 0.0f, 0.0f});
    entity.Add(MakeSource(2.0f, 5.0f));
    GetRenderExtractContext().selection = {entity.GetGuid()};

    // 停止中（編集中）のフレーム。
    scene.GetRunner().Run(scene.GetScene(), Scene::FrameAdvance{.run_play_only = false},
                          SDEngine::Tests::PHYSICS_STEP_SECONDS);
    CHECK(GetRenderExtractContext().scene.audio_ranges.size() == 2);
    CHECK(GetRenderExtractContext().scene.audio_icons.size() == 1);

    GetRenderExtractContext().scene.audio_ranges.clear();
    GetRenderExtractContext().scene.audio_icons.clear();
    scene.Step();
    CHECK(GetRenderExtractContext().scene.audio_ranges.size() == 2);
    CHECK(GetRenderExtractContext().scene.audio_icons.size() == 1);
}

TEST_CASE("audio gizmo extract: no allocation in steady state")
{
    const ExtractContextGuard guard;
    PhysicsTestScene scene;
    for (int32_t index = 0; index < 3; ++index)
    {
        const Scene::Entity entity = scene.Create("Entity", {static_cast<float>(index) * 2.0f, 0.0f, 0.0f});
        entity.Add(MakeSource(2.0f, 5.0f));
        GetRenderExtractContext().selection.push_back(entity.GetGuid());
    }
    RenderExtractSystem system;
    const auto run = [&]() {
        Scene::UpdateTransforms(scene.GetScene());
        Scene::SystemContext context{scene.GetScene(), {}};
        system.Update(context);
    };
    run();
    run();

    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    for (int32_t frame = 0; frame < 10; ++frame)
    {
        run();
    }
    const uint64_t after = SDEngine::Tests::GetThreadAllocationCount();

    CHECK(after == before);
    CHECK(GetRenderExtractContext().scene.audio_ranges.size() == 6);
    CHECK(GetRenderExtractContext().scene.audio_icons.size() == 3);
}
