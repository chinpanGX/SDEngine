#include <cmath>
#include <optional>
#include <string>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "Common/TestGuid.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/EntityInfo.h"
#include "Scene/Hierarchy.h"
#include "Scene/Scene.h"
#include "Scene/SceneDigest.h"
#include "Scene/SceneLoader.h"
#include "Scene/SceneWriter.h"
#include "Scene/Transform.h"
#include "Scene/UI/Canvas.h"
#include "Scene/UI/Image.h"
#include "Scene/UI/RectMask2D.h"
#include "Scene/UI/RectTransform.h"
#include "Scene/UI/UiHitTest.h"
#include "Scene/UI/UiLayoutResult.h"
#include "Scene/UI/UiLayoutSystem.h"

// Rect Mask 2D の切り取る四角と、当たり判定。期待値は、枠の 2 つの角から手で計算した値。
// 画面は 400 x 300、倍率は 1。枠は中心 (200, 150) の 100 x 100 で、Canvas の X は 150〜250、Y は 100〜200。
namespace
{
    using SDEngine::Guid;
    using SDEngine::Quaternion;
    using SDEngine::Vector2;
    using SDEngine::Scene::Canvas;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::EntityInfo;
    using SDEngine::Scene::Image;
    using SDEngine::Scene::RectMask2D;
    using SDEngine::Scene::RectTransform;
    using SDEngine::Scene::Transform;
    using SDEngine::Scene::UiLayoutResult;
    using SDEngine::Scene::UiRect;
    using SDEngine::Scene::UiScreenSize;
    using SDEngine::Tests::TestGuid;

    constexpr double RECT_TOLERANCE = 0.01;
    // Z まわりの 30 度と 90 度。
    constexpr Quaternion TURN_30{0.0f, 0.0f, 0.25881905f, 0.96592583f};
    constexpr Quaternion TURN_90{0.0f, 0.0f, 0.70710678f, 0.70710678f};

    struct MaskFixture
    {
        SDEngine::Scene::Scene scene;
        SDEngine::Scene::UiLayoutSystem system;
        uint32_t next_id = 1;
        Entity canvas;

        MaskFixture() : canvas(this->Make())
        {
            this->scene.SetUiScreenSize(UiScreenSize{400, 300});
            this->canvas.Add(Canvas{});
        }

        // parent の最後の子として作る。
        Entity Make(std::optional<Entity> parent = std::nullopt)
        {
            Entity entity = *this->scene.CreateEntity(TestGuid(this->next_id++));
            entity.Add(EntityInfo{});
            entity.Add(Transform{});
            if (parent)
            {
                const uint32_t index =
                    parent->Has<SDEngine::Scene::Children>()
                        ? static_cast<uint32_t>(parent->Read<SDEngine::Scene::Children>().children.size())
                        : 0;
                REQUIRE(this->scene.SetParent(entity, *parent, index).has_value());
            }
            return entity;
        }

        // アンカーと Pivot が中央の要素。position は、親の中心から見た自分の中心。
        Entity MakeRect(Entity parent, Vector2 size, Vector2 position = {})
        {
            Entity entity = this->Make(parent);
            entity.Add(RectTransform{.anchored_position = position, .size_delta = size});
            return entity;
        }

        Entity MakeMask(Entity parent, Vector2 size, Vector2 position = {})
        {
            Entity entity = this->MakeRect(parent, size, position);
            entity.Add(RectMask2D{});
            return entity;
        }

        Entity MakeImage(Entity parent, Vector2 size, Vector2 position = {})
        {
            Entity entity = this->MakeRect(parent, size, position);
            entity.Add(Image{});
            return entity;
        }

        // 既定の枠。
        Entity MakeFrame()
        {
            return this->MakeMask(this->canvas, {100.0f, 100.0f});
        }

        // 既定の子。Canvas の X は 210〜310 で、右の 60 が枠の外に出る。
        Entity MakeChild(Entity parent)
        {
            return this->MakeImage(parent, {100.0f, 100.0f}, {60.0f, 0.0f});
        }

        void Update()
        {
            this->system.Update(this->scene);
        }

        // 画面の px（左上が原点）にある、一番手前の Raycast Target。
        Guid Hit(float x, float y)
        {
            return SDEngine::Scene::FindTopRaycastTarget(this->scene, {x, y});
        }
    };

    void CheckClip(Entity entity, float min_x, float min_y, float max_x, float max_y)
    {
        REQUIRE(entity.Has<UiLayoutResult>());
        const UiLayoutResult& layout = entity.Read<UiLayoutResult>();
        REQUIRE(layout.has_clip);
        CHECK(std::abs(layout.clip.min.x - min_x) <= RECT_TOLERANCE);
        CHECK(std::abs(layout.clip.min.y - min_y) <= RECT_TOLERANCE);
        CHECK(std::abs(layout.clip.min.x + layout.clip.size.x - max_x) <= RECT_TOLERANCE);
        CHECK(std::abs(layout.clip.min.y + layout.clip.size.y - max_y) <= RECT_TOLERANCE);
    }

    void CheckEmptyClip(Entity entity)
    {
        REQUIRE(entity.Has<UiLayoutResult>());
        const UiLayoutResult& layout = entity.Read<UiLayoutResult>();
        CHECK(layout.has_clip);
        CHECK(layout.clip.size.x == 0.0f);
        CHECK(layout.clip.size.y == 0.0f);
    }

    void Turn(Entity entity, const Quaternion& rotation)
    {
        entity.Get<Transform>().local_rotation = rotation;
    }
}

TEST_CASE("ui rect mask: clip reaches the descendants")
{
    MaskFixture fixture;
    const Entity frame = fixture.MakeFrame();
    const Entity child = fixture.MakeChild(frame);
    const Entity grandchild = fixture.MakeImage(child, {10.0f, 10.0f});
    fixture.Update();

    CheckClip(child, 150.0f, 100.0f, 250.0f, 200.0f);
    CheckClip(grandchild, 150.0f, 100.0f, 250.0f, 200.0f);
    // 自分の Image は切り取らない。
    CHECK(!frame.Read<UiLayoutResult>().has_clip);
}

TEST_CASE("ui rect mask: nested masks intersect")
{
    MaskFixture fixture;
    const Entity frame = fixture.MakeFrame();
    // 中心 (240, 150)。X は 190〜290。
    const Entity inner = fixture.MakeMask(frame, {100.0f, 100.0f}, {40.0f, 0.0f});
    const Entity grandchild = fixture.MakeImage(inner, {10.0f, 10.0f});
    // X は 450〜550 で、外の枠と重ならない。
    const Entity apart = fixture.MakeMask(frame, {100.0f, 100.0f}, {300.0f, 0.0f});
    const Entity hidden = fixture.MakeImage(apart, {10.0f, 10.0f});
    fixture.Update();

    CheckClip(inner, 150.0f, 100.0f, 250.0f, 200.0f);
    CheckClip(grandchild, 190.0f, 100.0f, 250.0f, 200.0f);
    CheckEmptyClip(hidden);
}

TEST_CASE("ui rect mask: clipped area is not hit")
{
    MaskFixture fixture;
    const Entity frame = fixture.MakeFrame();
    const Entity child = fixture.MakeChild(frame);
    fixture.Update();
    CHECK((fixture.Hit(230.0f, 150.0f) == child.GetGuid()));
    CHECK((fixture.Hit(280.0f, 150.0f) == Guid{}));

    frame.Remove<RectMask2D>();
    fixture.Update();
    CHECK((fixture.Hit(280.0f, 150.0f) == child.GetGuid()));
}

TEST_CASE("ui rect mask: clipped area lets the ui behind through")
{
    MaskFixture fixture;
    const Entity back = fixture.MakeImage(fixture.canvas, {400.0f, 300.0f});
    const Entity frame = fixture.MakeFrame();
    const Entity child = fixture.MakeChild(frame);
    fixture.Update();
    CHECK((fixture.Hit(230.0f, 150.0f) == child.GetGuid()));
    CHECK((fixture.Hit(280.0f, 150.0f) == back.GetGuid()));
}

TEST_CASE("ui rect mask: rotated mask blocks the visible area outside the frame")
{
    MaskFixture fixture;
    const Entity frame = fixture.MakeFrame();
    Turn(frame, TURN_30);
    const Entity child = fixture.MakeImage(frame, {300.0f, 300.0f});
    fixture.Update();

    // px (200, 215) は Canvas の (200, 85)。切り取る四角（Y 81.70〜218.30）には入るが、回した枠の外にある。
    const UiLayoutResult& layout = child.Read<UiLayoutResult>();
    CHECK(SDEngine::Scene::IsInsideClip(layout, {200.0f, 85.0f}));
    CHECK(SDEngine::Scene::IsInsideClip(layout, {200.0f, 150.0f}));
    CHECK(!SDEngine::Scene::IsInsideClip(layout, {200.0f, 60.0f}));
    CHECK((fixture.Hit(200.0f, 215.0f) == Guid{}));
    CHECK((fixture.Hit(200.0f, 150.0f) == child.GetGuid()));
}

TEST_CASE("ui rect mask: every rotated ancestor is checked")
{
    MaskFixture fixture;
    const Entity frame = fixture.MakeFrame();
    Turn(frame, TURN_30);
    // 近いほうの枠は大きいので、点を含む。遠いほうの枠だけが、点を外す。
    const Entity middle = fixture.MakeMask(frame, {300.0f, 300.0f});
    const Entity child = fixture.MakeImage(middle, {300.0f, 300.0f});
    fixture.Update();
    CHECK((fixture.Hit(200.0f, 215.0f) == Guid{}));

    frame.Get<RectMask2D>().enabled = false;
    fixture.Update();
    CHECK((fixture.Hit(200.0f, 215.0f) == child.GetGuid()));
}

TEST_CASE("ui rect mask: mask on the root canvas uses the screen")
{
    MaskFixture fixture;
    fixture.canvas.Add(RectMask2D{});
    // 中心 (390, 150)。右の 40 が画面の外に出る。
    const Entity child = fixture.MakeImage(fixture.canvas, {100.0f, 100.0f}, {190.0f, 0.0f});
    fixture.Update();

    CheckClip(child, 0.0f, 0.0f, 400.0f, 300.0f);
    CHECK((fixture.Hit(380.0f, 150.0f) == child.GetGuid()));
}

TEST_CASE("ui rect mask: mask without a rect transform is ignored")
{
    MaskFixture fixture;
    const Entity frame = fixture.MakeFrame();
    const Entity plain = fixture.Make(frame);
    plain.Add(RectMask2D{});
    const Entity child = fixture.MakeChild(plain);
    fixture.Update();
    CheckClip(child, 150.0f, 100.0f, 250.0f, 200.0f);

    frame.Get<RectMask2D>().enabled = false;
    fixture.Update();
    CHECK(!child.Read<UiLayoutResult>().has_clip);
}

TEST_CASE("ui rect mask: rotated mask uses two corners")
{
    MaskFixture fixture;
    const Entity frame = fixture.MakeFrame();
    Turn(frame, TURN_30);
    const Entity child = fixture.MakeChild(frame);
    fixture.Update();
    // 左下の角 (-50, -50) は (-18.30, -68.30) に移る。右上の角は、符号が逆になる。
    CheckClip(child, 181.70f, 81.70f, 218.30f, 218.30f);
}

TEST_CASE("ui rect mask: quarter turn hides the descendants")
{
    MaskFixture fixture;
    const Entity frame = fixture.MakeFrame();
    Turn(frame, TURN_90);
    const Entity child = fixture.MakeImage(frame, {100.0f, 100.0f});
    const Entity grandchild = fixture.MakeImage(child, {50.0f, 50.0f});
    fixture.Update();

    // 左下の角は (50, -50)、右上の角は (-50, 50) に移り、幅が -100 になる。
    CheckEmptyClip(child);
    CheckEmptyClip(grandchild);
    CHECK((fixture.Hit(200.0f, 150.0f) == Guid{}));
}

TEST_CASE("ui rect mask: disabled mask does nothing")
{
    MaskFixture fixture;
    const Entity frame = fixture.MakeFrame();
    const Entity child = fixture.MakeChild(frame);
    fixture.Update();
    const uint64_t first = child.Read<UiLayoutResult>().layout_id;
    REQUIRE(child.Read<UiLayoutResult>().has_clip);

    frame.Get<RectMask2D>().enabled = false;
    fixture.Update();
    const uint64_t second = child.Read<UiLayoutResult>().layout_id;
    CHECK(!child.Read<UiLayoutResult>().has_clip);
    CHECK(second != first);
    CHECK((fixture.Hit(280.0f, 150.0f) == child.GetGuid()));

    fixture.Update();
    CHECK(child.Read<UiLayoutResult>().layout_id == second);
}

TEST_CASE("ui rect mask: saved values and allocation")
{
    MaskFixture fixture;
    const Entity frame = fixture.MakeFrame();
    const Entity inner = fixture.MakeMask(frame, {100.0f, 100.0f});
    const Entity child = fixture.MakeChild(inner);
    const auto digest_before = SDEngine::Scene::ComputeSceneDigest(fixture.scene);

    for (int frame_index = 0; frame_index < 3; ++frame_index)
    {
        fixture.Update();
        (void)fixture.Hit(230.0f, 150.0f);
    }
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    fixture.Update();
    const Guid hit = fixture.Hit(230.0f, 150.0f);
    CHECK(SDEngine::Tests::GetThreadAllocationCount() - before == 0);
    CHECK((hit == child.GetGuid()));
    CHECK(child.Read<UiLayoutResult>().has_clip);
    CHECK(SDEngine::Scene::ComputeSceneDigest(fixture.scene) == digest_before);
}

TEST_CASE("ui components: rect mask round trip")
{
    REQUIRE(SDEngine::Scene::ComponentRegistry::Get().Find("RectMask2D").has_value());
    CHECK(RectMask2D{}.enabled);

    SDEngine::Scene::Scene scene;
    const Guid guid = TestGuid(1);
    Entity entity = *scene.CreateEntity(guid);
    entity.Add(EntityInfo{.name = "ui"});
    entity.Add(Transform{});
    entity.Add(RectTransform{});
    entity.Add(RectMask2D{.enabled = false});

    const auto text = SDEngine::Scene::WriteSceneYaml(scene);
    REQUIRE(text.has_value());
    CAPTURE(*text);
    CHECK(text->find("RectMask2D") != std::string::npos);
    CHECK(text->find("m_Enabled:") != std::string::npos);

    SDEngine::Scene::Scene loaded;
    const auto result = SDEngine::Scene::LoadSceneYaml(loaded, *text);
    INFO((result.has_value() ? std::string() : result.error().message));
    REQUIRE(result.has_value());
    const auto loaded_entity = loaded.FindEntity(guid);
    REQUIRE(loaded_entity.has_value());
    REQUIRE(loaded_entity->Has<RectMask2D>());
    CHECK(!loaded_entity->Read<RectMask2D>().enabled);
}
