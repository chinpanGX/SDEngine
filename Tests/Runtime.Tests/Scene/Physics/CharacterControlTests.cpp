#include <algorithm>
#include <cmath>
#include <functional>
#include <initializer_list>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <Windows.h>

#include <doctest/doctest.h>

#include "Asset/AssetRegistry.h"
#include "Asset/BuiltinAssets.h"
#include "Common/AllocationCounter.h"
#include "Runtime/PhysicsMeshLibrary.h"
#include "Scene/Physics/CharacterControl.h"
#include "Scene/Physics/CharacterController.h"
#include "Scene/Physics/MeshCollider.h"
#include "Scene/Physics/PhysicsEvents.h"
#include "Scene/Physics/PhysicsQueries.h"
#include "Scene/Physics/PhysicsTestScene.h"
#include "Scene/Physics/RigidbodyControl.h"
#include "Scene/System.h"

namespace
{
    using SDEngine::Guid;
    using SDEngine::Vector3;
    using namespace SDEngine::Scene;
    using namespace SDEngine::Tests;

    // 既定の大きさで、上の面が y = 0 の床に立つエンティティの高さ（1 + Skin Width）。
    constexpr float STANDING_Y = 1.08f;
    constexpr float FALL_SPEED = 3.0f;

    using Action = std::function<void(SystemContext&)>;

    class ActionSystem final : public ISystem
    {
      public:
        explicit ActionSystem(const Action& action) : action(action)
        {
        }

        void Update(SystemContext& context) override
        {
            if (this->action)
            {
                this->action(context);
            }
        }

      private:
        const Action& action;
    };

    // 歩く動きを、Simulation のシステムから呼ぶシーン。on_simulation は、毎フレーム 1 回動く。
    struct WalkScene
    {
        // test より先に置く。システムが、これを指すため。
        Action on_simulation;
        PhysicsTestScene test{{SystemDesc{.name = "CharacterControlTestSystem",
                                          .timing = SDEngine::FrameTiming::Simulation,
                                          .factory = [this]() -> std::unique_ptr<ISystem> {
                                              return std::make_unique<ActionSystem>(this->on_simulation);
                                          }}}};

        [[nodiscard]] Entity AddCharacter(const std::string& name, const Vector3& position,
                                          const CharacterController& controller = {})
        {
            const Entity entity = this->test.Create(name, position);
            entity.Add(controller);
            return entity;
        }

        [[nodiscard]] Entity AddStaticBox(const std::string& name, const Vector3& position, const Vector3& size,
                                          bool is_trigger = false)
        {
            const Entity entity = this->test.Create(name, position);
            BoxCollider collider;
            collider.size = size;
            collider.is_trigger = is_trigger;
            entity.Add(collider);
            return entity;
        }

        // 1 フレームだけ action を動かす。
        void RunOnce(float seconds, const Action& action)
        {
            this->on_simulation = action;
            this->test.RunFrame(seconds);
            this->on_simulation = nullptr;
        }

        // 1 フレームに 1 刻みで、entity を motion だけ動かす。
        CollisionSides MoveOnce(Entity entity, const Vector3& motion)
        {
            CollisionSides sides;
            this->RunOnce(PHYSICS_STEP_SECONDS, [&](SystemContext& context) {
                sides = CharacterControl(context.scene, entity).Move(motion);
            });
            return sides;
        }

        [[nodiscard]] bool IsGrounded(Entity entity)
        {
            return CharacterControl(this->test.GetScene(), entity).IsGrounded();
        }

        [[nodiscard]] std::span<const CharacterHit> GetHits(Entity entity)
        {
            return CharacterControl(this->test.GetScene(), entity).GetHits();
        }
    };

    [[nodiscard]] bool HasHit(std::span<const CharacterHit> hits, const Guid& entity)
    {
        return std::any_of(hits.begin(), hits.end(), [&](const CharacterHit& hit) { return hit.entity == entity; });
    }
}

TEST_CASE("character control: grounded on a floor and not past the edge")
{
    for (const bool uses_simple_move : {true, false})
    {
        for (const float frame_seconds : {PHYSICS_STEP_SECONDS, 1.0f / 144.0f})
        {
            CAPTURE(uses_simple_move);
            CAPTURE(frame_seconds);
            WalkScene walk;
            static_cast<void>(walk.test.AddFloor());
            // 床の端は x = 10。
            const Entity player = walk.AddCharacter("Player", {9.0f, 1.5f, 0.0f});
            static_cast<void>(walk.MoveOnce(player, {0.0f, -1.0f, 0.0f}));
            REQUIRE(walk.IsGrounded(player));
            const float floor_y = walk.test.World(player).y;
            CHECK(IsNear(floor_y, STANDING_Y, 0.005f));

            const Action step = [&](SystemContext& context) {
                CharacterControl control(context.scene, player);
                if (uses_simple_move)
                {
                    static_cast<void>(control.SimpleMove({3.0f, 0.0f, 0.0f}));
                }
                else
                {
                    const float delta = context.time.delta_seconds;
                    static_cast<void>(control.Move({3.0f * delta, -FALL_SPEED * delta, 0.0f}));
                }
            };
            int grounded_count = 0;
            for (int frame = 0; frame < 10; ++frame)
            {
                walk.RunOnce(frame_seconds, step);
                grounded_count += walk.IsGrounded(player) ? 1 : 0;
            }
            CHECK(grounded_count == 10);
            // そのまま、端の外へ 1 m 出る。
            for (int frame = 0; frame < 2000 && walk.test.World(player).x < 11.0f; ++frame)
            {
                walk.RunOnce(frame_seconds, step);
            }
            CHECK(walk.test.World(player).x >= 11.0f);
            CHECK_FALSE(walk.IsGrounded(player));
            CHECK(walk.test.World(player).y < floor_y - 0.05f);
        }
    }
    SUBCASE("a horizontal move does not ground")
    {
        WalkScene walk;
        static_cast<void>(walk.test.AddFloor());
        const Entity player = walk.AddCharacter("Player", {0.0f, 1.5f, 0.0f});
        static_cast<void>(walk.MoveOnce(player, {0.0f, -1.0f, 0.0f}));
        REQUIRE(walk.IsGrounded(player));
        const CollisionSides sides = walk.MoveOnce(player, {0.1f, 0.0f, 0.0f});
        CHECK_FALSE(sides.below);
        CHECK_FALSE(walk.IsGrounded(player));
        CHECK(IsNear(walk.test.World(player), {0.1f, STANDING_Y, 0.0f}, 0.005f));
    }
}

TEST_CASE("character control: move does not add gravity")
{
    WalkScene walk;
    const Entity player = walk.AddCharacter("Player", {0.0f, 5.0f, 0.0f});
    for (int frame = 0; frame < 60; ++frame)
    {
        static_cast<void>(walk.MoveOnce(player, {0.05f, 0.0f, 0.0f}));
        CHECK_FALSE(walk.IsGrounded(player));
    }
    CHECK(IsNear(walk.test.World(player), {3.0f, 5.0f, 0.0f}, 0.001f));
}

TEST_CASE("character control: a box is not pushed")
{
    for (const bool is_asleep : {false, true})
    {
        CAPTURE(is_asleep);
        WalkScene walk;
        static_cast<void>(walk.test.AddFloor());
        const Entity box = walk.test.AddBox("Box", {2.0f, 0.5f, 0.0f});
        const Entity player = walk.AddCharacter("Player", {0.0f, STANDING_Y, 0.0f});
        walk.test.Step(20);
        if (is_asleep)
        {
            RigidbodyControl(walk.test.GetScene(), box).Sleep();
            walk.test.Step();
        }
        const Transform settled = box.Read<Transform>();
        bool has_side = false;
        bool has_box_hit = false;
        for (int frame = 0; frame < 100; ++frame)
        {
            const CollisionSides sides =
                walk.MoveOnce(player, {2.0f * PHYSICS_STEP_SECONDS, -FALL_SPEED * PHYSICS_STEP_SECONDS, 0.0f});
            has_side = has_side || sides.sides;
            const std::span<const CharacterHit> hits = walk.GetHits(player);
            if (HasHit(hits, box.GetGuid()))
            {
                has_box_hit = true;
                CHECK(std::count_if(hits.begin(), hits.end(),
                                    [&](const CharacterHit& hit) { return hit.entity == box.GetGuid(); }) == 1);
            }
        }
        CHECK(has_side);
        CHECK(has_box_hit);
        CHECK(IsNear(box.Read<Transform>().local_position, settled.local_position, 0.001f));
        CHECK(IsNearRotation(box.Read<Transform>().local_rotation, settled.local_rotation, 0.001f));
        // 箱の面は x = 1.5。
        CHECK(IsNear(walk.test.World(player).x, 1.5f - 0.58f, 0.01f));
    }
    SUBCASE("stands on the box")
    {
        for (const bool is_asleep : {false, true})
        {
            CAPTURE(is_asleep);
            WalkScene walk;
            static_cast<void>(walk.test.AddFloor());
            const Entity box = walk.test.AddBox("Box", {2.0f, 0.5f, 0.0f});
            const Entity player = walk.AddCharacter("Player", {2.0f, 3.0f, 0.0f});
            walk.test.Step(20);
            if (is_asleep)
            {
                RigidbodyControl(walk.test.GetScene(), box).Sleep();
                walk.test.Step();
            }
            const Transform settled = box.Read<Transform>();
            for (int frame = 0; frame < 100; ++frame)
            {
                static_cast<void>(walk.MoveOnce(player, {0.0f, -FALL_SPEED * PHYSICS_STEP_SECONDS, 0.0f}));
            }
            CHECK(walk.IsGrounded(player));
            CHECK(HasHit(walk.GetHits(player), box.GetGuid()));
            // 箱の上の面は y = 1。
            CHECK(IsNear(walk.test.World(player).y, 1.0f + STANDING_Y, 0.01f));
            CHECK(IsNear(box.Read<Transform>().local_position, settled.local_position, 0.001f));
            CHECK(IsNearRotation(box.Read<Transform>().local_rotation, settled.local_rotation, 0.001f));
        }
    }
}

TEST_CASE("character control: the ceiling returns above")
{
    WalkScene walk;
    static_cast<void>(walk.test.AddFloor());
    static_cast<void>(walk.AddStaticBox("Ceiling", {0.0f, 3.5f, 0.0f}, {4.0f, 1.0f, 4.0f}));
    static_cast<void>(walk.AddStaticBox("Wall", {3.0f, 2.0f, 0.0f}, {1.0f, 4.0f, 4.0f}));
    const Entity player = walk.AddCharacter("Player", {0.0f, 1.5f, 0.0f});
    const CollisionSides down = walk.MoveOnce(player, {0.0f, -1.0f, 0.0f});
    CHECK(down.below);
    CHECK_FALSE(down.sides);
    CHECK_FALSE(down.above);
    const CollisionSides side = walk.MoveOnce(player, {3.0f, 0.0f, 0.0f});
    CHECK(side.sides);
    CHECK_FALSE(side.below);
    CHECK_FALSE(side.above);
    const CollisionSides up = walk.MoveOnce(player, {0.0f, 2.0f, 0.0f});
    CHECK(up.above);
    CHECK_FALSE(up.sides);
    CHECK_FALSE(up.below);
}

TEST_CASE("character control: a raycast hits the capsule")
{
    WalkScene walk;
    const Entity player = walk.AddCharacter("Player", {0.0f, 1.0f, 0.0f});
    const auto cast_side = [&](SystemContext& context) {
        return Raycast(context.scene, {-5.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f});
    };
    // 刻みの無いフレーム。部品だけのシーンでも、世界ができる。
    walk.RunOnce(0.001f, [&](SystemContext& context) {
        const auto side = cast_side(context);
        REQUIRE(side.has_value());
        CHECK(side->entity == player.GetGuid());
        CHECK(side->collider == player.GetGuid());
        // 体は、Radius と Height の 0.8 倍。
        CHECK(IsNear(side->point.x, -0.4f, 0.001f));
        const auto top = Raycast(context.scene, {0.0f, 5.0f, 0.0f}, {0.0f, -1.0f, 0.0f});
        REQUIRE(top.has_value());
        CHECK(IsNear(top->point.y, 1.8f, 0.001f));
        // Move は、体を移さない。
        static_cast<void>(CharacterControl(context.scene, player).Move({1.0f, 0.0f, 0.0f}));
        const auto moved = cast_side(context);
        REQUIRE(moved.has_value());
        CHECK(IsNear(moved->point.x, -0.4f, 0.001f));
    });
    CHECK(IsNear(walk.test.World(player).x, 1.0f, 0.001f));
    walk.RunOnce(PHYSICS_STEP_SECONDS, [&](SystemContext& context) {
        const auto side = cast_side(context);
        REQUIRE(side.has_value());
        CHECK(IsNear(side->point.x, 0.6f, 0.001f));
        player.Get<CharacterController>().enabled = false;
        CHECK_FALSE(cast_side(context).has_value());
        player.Get<CharacterController>().enabled = true;
        const auto restored = cast_side(context);
        REQUIRE(restored.has_value());
        CHECK(IsNear(restored->point.x, 0.6f, 0.001f));
    });
}

TEST_CASE("character control: a written transform is lost by a move in the same frame")
{
    WalkScene walk;
    const Entity parent = walk.test.Create("Parent", {0.0f, 0.0f, 0.0f});
    const Entity player = walk.test.CreateChild(parent, "Player", {1.0f, 2.0f, 0.0f});
    player.Add(CharacterController{});
    walk.test.Step();
    // 刻みは、フレームの中でシステムより先に動く。書くのと Move を、同じシステムの中で続けて行う。
    walk.RunOnce(PHYSICS_STEP_SECONDS, [&](SystemContext& context) {
        walk.test.Local(player).local_position = {5.0f, 3.0f, 0.0f};
        static_cast<void>(CharacterControl(context.scene, player).Move({0.1f, 0.0f, 0.0f}));
    });
    CHECK(IsNear(walk.test.World(player), {1.1f, 2.0f, 0.0f}, 0.001f));
    // 親を動かしても、前の刻みのワールドの位置から動く。
    walk.RunOnce(PHYSICS_STEP_SECONDS, [&](SystemContext& context) {
        walk.test.Local(parent).local_position = {5.0f, 0.0f, 0.0f};
        static_cast<void>(CharacterControl(context.scene, player).Move({0.1f, 0.0f, 0.0f}));
    });
    CHECK(IsNear(walk.test.World(player), {1.2f, 2.0f, 0.0f}, 0.001f));
    // 書いてから 1 刻みすると、書いた位置から動く。
    walk.test.Local(parent).local_position = {0.0f, 0.0f, 0.0f};
    walk.test.Local(player).local_position = {5.0f, 3.0f, 0.0f};
    walk.test.Step();
    static_cast<void>(walk.MoveOnce(player, {0.1f, 0.0f, 0.0f}));
    CHECK(IsNear(walk.test.World(player), {5.1f, 3.0f, 0.0f}, 0.001f));
}

TEST_CASE("character control: triggers report enter stay and exit")
{
    for (const bool has_capsule : {false, true})
    {
        CAPTURE(has_capsule);
        WalkScene walk;
        const Entity trigger = walk.AddStaticBox("Trigger", {3.0f, 1.0f, 0.0f}, {2.0f, 2.0f, 2.0f}, true);
        const Entity player = walk.AddCharacter("Player", {0.0f, 1.0f, 0.0f});
        if (has_capsule)
        {
            player.Add(CapsuleCollider{});
        }
        int enter_count = 0;
        int stay_count = 0;
        int exit_count = 0;
        for (int frame = 0; frame < 80; ++frame)
        {
            walk.RunOnce(PHYSICS_STEP_SECONDS, [&](SystemContext& context) {
                for (const TriggerEvent& event : GetTriggerEvents(context.scene))
                {
                    const bool is_pair = (event.entity_a == trigger.GetGuid() && event.entity_b == player.GetGuid()) ||
                                         (event.entity_b == trigger.GetGuid() && event.entity_a == player.GetGuid());
                    CHECK(is_pair);
                    enter_count += event.type == PhysicsEventType::Enter ? 1 : 0;
                    stay_count += event.type == PhysicsEventType::Stay ? 1 : 0;
                    exit_count += event.type == PhysicsEventType::Exit ? 1 : 0;
                }
                static_cast<void>(CharacterControl(context.scene, player).Move({0.1f, 0.0f, 0.0f}));
            });
        }
        // 同じエンティティの Capsule Collider は動かない体なので、動かない Trigger との知らせを出さない。
        // キャラクターの体と取り違えて、知らせを増やしも落としもしない。
        CHECK(enter_count == 1);
        CHECK(stay_count > 0);
        CHECK(exit_count == 1);
        // Trigger に止められない。
        CHECK(IsNear(walk.test.World(player).x, 8.0f, 0.001f));
    }
}

TEST_CASE("character control: characters block each other")
{
    // 中心の間は、Radius 2 つ + 動く側の Skin Width。
    constexpr float GAP = 1.08f;
    SUBCASE("an other that never moves")
    {
        WalkScene walk;
        const Entity player = walk.AddCharacter("Player", {0.0f, 1.0f, 0.0f});
        const Entity other = walk.AddCharacter("Other", {3.0f, 1.0f, 0.0f});
        bool has_other_hit = false;
        for (int frame = 0; frame < 80; ++frame)
        {
            static_cast<void>(walk.MoveOnce(player, {0.05f, 0.0f, 0.0f}));
            has_other_hit = has_other_hit || HasHit(walk.GetHits(player), other.GetGuid());
        }
        CHECK(has_other_hit);
        CHECK(IsNear(walk.test.World(other).x - walk.test.World(player).x, GAP, 0.01f));
        // 触れたあとも押し続ける。
        for (int frame = 0; frame < 20; ++frame)
        {
            static_cast<void>(walk.MoveOnce(player, {0.05f, 0.0f, 0.0f}));
            CHECK(HasHit(walk.GetHits(player), other.GetGuid()));
        }
        CHECK(IsNear(walk.test.World(other).x - walk.test.World(player).x, GAP, 0.01f));
        CHECK(IsNear(walk.test.World(other), {3.0f, 1.0f, 0.0f}, 0.0f));
    }
    SUBCASE("both walk in the same frame")
    {
        // 1 フレームに 1 回ずつと、刻みをはさまずに 2 回ずつ。
        for (const int moves_per_frame : {1, 2})
        {
            CAPTURE(moves_per_frame);
            WalkScene walk;
            const Entity player = walk.AddCharacter("Player", {0.0f, 1.0f, 0.0f});
            const Entity other = walk.AddCharacter("Other", {3.0f, 1.0f, 0.0f});
            bool has_other_hit = false;
            bool has_player_hit = false;
            const float distance = 0.05f / static_cast<float>(moves_per_frame);
            for (int frame = 0; frame < 80; ++frame)
            {
                walk.RunOnce(PHYSICS_STEP_SECONDS, [&](SystemContext& context) {
                    for (int move = 0; move < moves_per_frame; ++move)
                    {
                        static_cast<void>(CharacterControl(context.scene, player).Move({distance, 0.0f, 0.0f}));
                        has_other_hit = has_other_hit || HasHit(walk.GetHits(player), other.GetGuid());
                        static_cast<void>(CharacterControl(context.scene, other).Move({-distance, 0.0f, 0.0f}));
                        has_player_hit = has_player_hit || HasHit(walk.GetHits(other), player.GetGuid());
                    }
                });
            }
            CHECK(has_other_hit);
            CHECK(has_player_hit);
            CHECK(IsNear(walk.test.World(other).x - walk.test.World(player).x, GAP, 0.01f));
        }
    }
    SUBCASE("an other that was just made")
    {
        WalkScene walk;
        const Entity player = walk.AddCharacter("Player", {0.0f, 1.0f, 0.0f});
        walk.test.Step(2);
        const Entity other = walk.AddCharacter("Other", {1.1f, 1.0f, 0.0f});
        // 刻みをはさまずに歩く。
        static_cast<void>(walk.MoveOnce(player, {0.05f, 0.0f, 0.0f}));
        CHECK(HasHit(walk.GetHits(player), other.GetGuid()));
        CHECK(IsNear(walk.test.World(other).x - walk.test.World(player).x, GAP, 0.01f));
        CHECK(IsNear(walk.test.World(other), {1.1f, 1.0f, 0.0f}, 0.0f));
    }
    SUBCASE("an other that was placed by its transform")
    {
        WalkScene walk;
        const Entity player = walk.AddCharacter("Player", {0.0f, 1.0f, 0.0f});
        const Entity other = walk.AddCharacter("Other", {3.0f, 1.0f, 0.0f});
        walk.test.Step();
        walk.test.Local(other).local_position = {6.0f, 1.0f, 0.0f};
        walk.test.Step();
        for (int frame = 0; frame < 120; ++frame)
        {
            static_cast<void>(walk.MoveOnce(player, {0.05f, 0.0f, 0.0f}));
        }
        // 前の位置（x = 3）では止まらない。
        CHECK(IsNear(walk.test.World(player).x, 6.0f - GAP, 0.01f));
        CHECK(IsNear(walk.test.World(other), {6.0f, 1.0f, 0.0f}, 0.0f));
    }
}

TEST_CASE("character control: simple move falls with gravity")
{
    const auto simple_move = [](WalkScene& walk, Entity entity, float seconds) {
        bool is_grounded = false;
        walk.RunOnce(seconds, [&](SystemContext& context) {
            is_grounded = CharacterControl(context.scene, entity).SimpleMove({3.0f, 100.0f, 0.0f});
        });
        return is_grounded;
    };
    // 1 回目から 10 回目までの速さの合計は、重力 × 時間 × 55。
    const auto get_fall = [](WalkScene& walk, float count) {
        return walk.test.GetScene().GetGravity().y * PHYSICS_STEP_SECONDS * PHYSICS_STEP_SECONDS * count;
    };
    SUBCASE("in the air")
    {
        for (const bool changes_gravity : {false, true})
        {
            CAPTURE(changes_gravity);
            WalkScene walk;
            if (changes_gravity)
            {
                walk.test.GetScene().SetGravity({0.0f, -20.0f, 0.0f});
            }
            const Entity player = walk.AddCharacter("Player", {0.0f, 50.0f, 0.0f});
            for (int frame = 0; frame < 10; ++frame)
            {
                CHECK_FALSE(simple_move(walk, player, PHYSICS_STEP_SECONDS));
            }
            const Vector3 position = walk.test.World(player);
            // 渡した y は効かない。
            CHECK(IsNear(position.y - 50.0f, get_fall(walk, 55.0f), 0.0001f));
            // 空中で始めると、渡した速さを使わない。
            CHECK(IsNear(position.x, 0.0f, 0.0f));
        }
    }
    SUBCASE("the floor goes away")
    {
        for (const float frame_seconds : {PHYSICS_STEP_SECONDS, 1.0f / 144.0f})
        {
            CAPTURE(frame_seconds);
            WalkScene walk;
            const Entity floor = walk.test.AddFloor();
            const Entity player = walk.AddCharacter("Player", {0.0f, 1.5f, 0.0f});
            bool is_grounded = false;
            for (int frame = 0; frame < 200 && !is_grounded; ++frame)
            {
                is_grounded = simple_move(walk, player, PHYSICS_STEP_SECONDS);
            }
            REQUIRE(is_grounded);
            walk.test.GetScene().DestroyEntity(floor);
            walk.test.Step();
            const float start_y = walk.test.World(player).y;
            if (frame_seconds == PHYSICS_STEP_SECONDS)
            {
                for (int frame = 0; frame < 10; ++frame)
                {
                    CHECK_FALSE(simple_move(walk, player, frame_seconds));
                }
                // 着いたあとは、縦の速さが 0 から始まる。
                CHECK(IsNear(walk.test.World(player).y - start_y, get_fall(walk, 55.0f), 0.0001f));
            }
            else
            {
                for (int frame = 0; frame < 144; ++frame)
                {
                    static_cast<void>(simple_move(walk, player, frame_seconds));
                }
                CHECK(walk.test.World(player).y < start_y - 1.0f);
            }
        }
    }
    SUBCASE("turned off and on in the air")
    {
        WalkScene walk;
        const Entity player = walk.AddCharacter("Player", {0.0f, 50.0f, 0.0f});
        for (int frame = 0; frame < 5; ++frame)
        {
            CHECK_FALSE(simple_move(walk, player, PHYSICS_STEP_SECONDS));
        }
        player.Get<CharacterController>().enabled = false;
        const float paused_y = walk.test.World(player).y;
        CHECK_FALSE(simple_move(walk, player, PHYSICS_STEP_SECONDS));
        CHECK(IsNear(walk.test.World(player).y, paused_y, 0.0f));
        player.Get<CharacterController>().enabled = true;
        walk.test.Step();
        CHECK_FALSE(simple_move(walk, player, PHYSICS_STEP_SECONDS));
        // 6 回目の速さで落ちる。
        CHECK(IsNear(walk.test.World(player).y - paused_y, get_fall(walk, 6.0f), 0.0001f));
    }
}

TEST_CASE("character control: small moves are ignored")
{
    WalkScene walk;
    static_cast<void>(walk.test.AddFloor());
    const Entity player = walk.AddCharacter("Player", {0.0f, 1.5f, 0.0f});
    static_cast<void>(walk.MoveOnce(player, {0.0f, -1.0f, 0.0f}));
    REQUIRE(walk.IsGrounded(player));
    const Vector3 start = walk.test.World(player);
    const CollisionSides small = walk.MoveOnce(player, {0.0f, -0.0009f, 0.0f});
    CHECK_FALSE(small.below);
    CHECK_FALSE(walk.IsGrounded(player));
    static_cast<void>(walk.MoveOnce(player, {0.0009f, 0.0f, 0.0f}));
    CHECK(IsSameBits(walk.test.World(player), start));
    static_cast<void>(walk.MoveOnce(player, {0.0011f, 0.0f, 0.0f}));
    CHECK(IsNear(walk.test.World(player).x - start.x, 0.0011f, 0.0001f));
    player.Get<CharacterController>().min_move_distance = 0.0f;
    const float before = walk.test.World(player).x;
    static_cast<void>(walk.MoveOnce(player, {0.0009f, 0.0f, 0.0f}));
    CHECK(IsNear(walk.test.World(player).x - before, 0.0009f, 0.0001f));
}

TEST_CASE("character control: unusable values warn once")
{
    SUBCASE("an unusable component")
    {
        struct Variant
        {
            const char* name;
            // 部品の値か、親の拡大を壊す。
            void (*set)(CharacterController& controller, Transform& parent, bool is_broken);
            const char* reason;
        };
        const Variant variants[]{
            {"a zero radius",
             [](CharacterController& controller, Transform&, bool is_broken) {
                 controller.radius = is_broken ? 0.0f : 0.5f;
             },
             "大きさが 0 以下"},
            {"a negative step offset",
             [](CharacterController& controller, Transform&, bool is_broken) {
                 controller.step_offset = is_broken ? -0.1f : 0.3f;
             },
             "大きさが 0 以下"},
            {"a zero skin width",
             [](CharacterController& controller, Transform&, bool is_broken) {
                 controller.skin_width = is_broken ? 0.0f : 0.08f;
             },
             "大きさが 0 以下"},
            {"a parent scaled to zero",
             [](CharacterController&, Transform& parent, bool is_broken) {
                 parent.local_scale = is_broken ? Vector3{0.0f, 0.0f, 0.0f} : Vector3{1.0f, 1.0f, 1.0f};
             },
             "親の拡大が 0"},
            {"a parent scaled to zero on one axis",
             [](CharacterController&, Transform& parent, bool is_broken) {
                 parent.local_scale = is_broken ? Vector3{0.0f, 1.0f, 1.0f} : Vector3{1.0f, 1.0f, 1.0f};
             },
             "親の拡大が 0"},
        };
        for (const Variant& variant : variants)
        {
            CAPTURE(variant.name);
            PhysicsLogCapture log;
            WalkScene walk;
            const Entity parent = walk.test.Create("Parent", {0.0f, 0.0f, 0.0f});
            const Entity player = walk.test.CreateChild(parent, "Player", {0.0f, 1.0f, 0.0f});
            player.Add(CharacterController{});
            variant.set(player.Get<CharacterController>(), walk.test.Local(parent), true);
            for (int frame = 0; frame < 10; ++frame)
            {
                const CollisionSides sides = walk.MoveOnce(player, {0.1f, 0.0f, 0.0f});
                CHECK_FALSE((sides.sides || sides.above || sides.below));
            }
            CHECK(IsSameBits(walk.test.Local(player).local_position, Vector3{0.0f, 1.0f, 0.0f}));
            CHECK(log.Count("CharacterController") == 1);
            CHECK(log.Count("CharacterController", variant.reason) == 1);
            // 直すと動く。もう一度使えなくすると、また 1 回出す。
            variant.set(player.Get<CharacterController>(), walk.test.Local(parent), false);
            walk.test.Step();
            static_cast<void>(walk.MoveOnce(player, {0.1f, 0.0f, 0.0f}));
            CHECK(IsNear(walk.test.World(player).x, 0.1f, 0.001f));
            variant.set(player.Get<CharacterController>(), walk.test.Local(parent), true);
            walk.test.Step(3);
            CHECK(log.Count("CharacterController") == 2);
            CHECK(log.Count("CharacterController", variant.reason) == 2);
        }
    }
    SUBCASE("a motion that is not a number")
    {
        PhysicsLogCapture log;
        WalkScene walk;
        const Entity first = walk.AddCharacter("First", {0.0f, 1.0f, 0.0f});
        const Entity second = walk.AddCharacter("Second", {5.0f, 1.0f, 0.0f});
        for (int frame = 0; frame < 10; ++frame)
        {
            walk.RunOnce(PHYSICS_STEP_SECONDS, [&](SystemContext& context) {
                const float nan = std::numeric_limits<float>::quiet_NaN();
                static_cast<void>(CharacterControl(context.scene, first).Move({nan, 0.0f, 0.0f}));
                static_cast<void>(CharacterControl(context.scene, second).Move({0.0f, nan, 0.0f}));
            });
        }
        CHECK(log.Count("CharacterControl:") == 1);
        CHECK(IsSameBits(walk.test.World(first), Vector3{0.0f, 1.0f, 0.0f}));
        CHECK(IsSameBits(walk.test.World(second), Vector3{5.0f, 1.0f, 0.0f}));
    }
}

TEST_CASE("character control: inactive targets do nothing")
{
    // 再生中でない。シーンは同時に 1 つしか作れないので、先に済ませる。
    {
        WalkScene stopped;
        const Entity idle = stopped.AddCharacter("Idle", {0.0f, 1.5f, 0.0f});
        stopped.test.RunFrame(PHYSICS_STEP_SECONDS, false);
        const CollisionSides sides = CharacterControl(stopped.test.GetScene(), idle).Move({1.0f, -1.0f, 0.0f});
        CHECK_FALSE((sides.sides || sides.above || sides.below));
        CHECK_FALSE(CharacterControl(stopped.test.GetScene(), idle).SimpleMove({1.0f, 0.0f, 0.0f}));
        CHECK(IsSameBits(stopped.test.World(idle), Vector3{0.0f, 1.5f, 0.0f}));
        CHECK_FALSE(stopped.IsGrounded(idle));
        CHECK(stopped.GetHits(idle).empty());
    }
    WalkScene walk;
    static_cast<void>(walk.test.AddFloor());
    const Entity player = walk.AddCharacter("Player", {0.0f, 1.5f, 0.0f});
    const Entity plain = walk.test.Create("Plain", {4.0f, 1.5f, 0.0f});
    static_cast<void>(walk.MoveOnce(player, {0.0f, -1.0f, 0.0f}));
    REQUIRE(walk.IsGrounded(player));
    REQUIRE(walk.GetHits(player).size() == 1);

    SUBCASE("no component")
    {
        const CollisionSides sides = walk.MoveOnce(plain, {0.0f, -1.0f, 0.0f});
        CHECK_FALSE((sides.sides || sides.above || sides.below));
        CHECK_FALSE(walk.IsGrounded(plain));
        CHECK(walk.GetHits(plain).empty());
        CHECK(IsSameBits(walk.test.World(plain), Vector3{4.0f, 1.5f, 0.0f}));
    }
    SUBCASE("turned off")
    {
        const Vector3 start = walk.test.World(player);
        player.Get<CharacterController>().enabled = false;
        const CollisionSides sides = walk.MoveOnce(player, {1.0f, -1.0f, 0.0f});
        CHECK_FALSE((sides.sides || sides.above || sides.below));
        CHECK(IsSameBits(walk.test.World(player), start));
        // 無効では、前の値を返す。
        CHECK(walk.IsGrounded(player));
        CHECK(walk.GetHits(player).empty());
    }
    SUBCASE("a destroyed entity")
    {
        walk.test.GetScene().DestroyEntity(player);
        const CollisionSides sides = walk.MoveOnce(player, {1.0f, -1.0f, 0.0f});
        CHECK_FALSE((sides.sides || sides.above || sides.below));
        CHECK_FALSE(walk.IsGrounded(player));
        CHECK(walk.GetHits(player).empty());
        walk.test.Step(2);
        CHECK_FALSE(walk.IsGrounded(player));
        CHECK(walk.GetHits(player).empty());
    }
    SUBCASE("an inactive ancestor")
    {
        const Entity parent = walk.test.Create("Parent", {0.0f, 0.0f, 0.0f});
        REQUIRE(walk.test.GetScene().SetParent(player, parent, 0xffffffffu).has_value());
        const Vector3 start = walk.test.World(player);
        parent.Get<EntityInfo>().is_active = false;
        const CollisionSides sides = walk.MoveOnce(player, {1.0f, -1.0f, 0.0f});
        CHECK_FALSE((sides.sides || sides.above || sides.below));
        CHECK(IsSameBits(walk.test.World(player), start));
        CHECK(walk.IsGrounded(player));
        CHECK(walk.GetHits(player).empty());
    }
}

TEST_CASE("character control: the walked distance does not depend on the frame rate")
{
    enum class Stage
    {
        Flat,
        Slope,
        Wall
    };
    const auto walk_five_seconds = [](Stage stage, float frame_seconds, int frame_count, bool uses_simple_move) {
        WalkScene walk;
        Vector3 start{-9.0f, 1.5f, 0.0f};
        Vector3 speed{3.0f, 0.0f, 0.0f};
        if (stage == Stage::Slope)
        {
            // +X へ 20 度で上る坂。上の面は、x = 0 で y = 0.5 / cos(20 度)。
            const float radians = DirectX::XMConvertToRadians(20.0f);
            const Entity slope = walk.test.Create("Slope", {0.0f, 0.0f, 0.0f}, AxisAngle({0.0f, 0.0f, 1.0f}, 20.0f));
            BoxCollider collider;
            collider.size = {60.0f, 1.0f, 8.0f};
            slope.Add(collider);
            start.y += 0.5f / std::cos(radians) + start.x * std::tan(radians);
        }
        else
        {
            static_cast<void>(walk.test.AddFloor());
        }
        if (stage == Stage::Wall)
        {
            // 面が z = 1 の壁へ斜めに歩き、壁に沿って進む。
            static_cast<void>(walk.AddStaticBox("Wall", {0.0f, 1.0f, 1.5f}, {20.0f, 2.0f, 1.0f}));
            speed.z = 1.0f;
        }
        const Entity player = walk.AddCharacter("Player", start);
        static_cast<void>(walk.MoveOnce(player, {0.0f, -1.0f, 0.0f}));
        REQUIRE(walk.IsGrounded(player));
        const Action step = [&](SystemContext& context) {
            CharacterControl control(context.scene, player);
            if (uses_simple_move)
            {
                static_cast<void>(control.SimpleMove(speed));
            }
            else
            {
                const float delta = context.time.delta_seconds;
                static_cast<void>(control.Move({speed.x * delta, -FALL_SPEED * delta, speed.z * delta}));
            }
        };
        const float start_x = walk.test.World(player).x;
        for (int frame = 0; frame < frame_count; ++frame)
        {
            walk.RunOnce(frame_seconds, step);
        }
        const Vector3 end = walk.test.World(player);
        return Vector3{end.x - start_x, end.y, end.z};
    };
    for (const Stage stage : {Stage::Flat, Stage::Slope, Stage::Wall})
    {
        for (const bool uses_simple_move : {true, false})
        {
            CAPTURE(static_cast<int>(stage));
            CAPTURE(uses_simple_move);
            const Vector3 slow = walk_five_seconds(stage, 1.0f / 30.0f, 150, uses_simple_move);
            const Vector3 fast = walk_five_seconds(stage, 1.0f / 144.0f, 720, uses_simple_move);
            CHECK(IsNear(slow, fast, 0.05f));
            if (stage == Stage::Flat)
            {
                CHECK(IsNear(slow.x, 15.0f, 0.05f));
                CHECK(IsNear(fast.x, 15.0f, 0.05f));
            }
            else
            {
                // 止まっていないこと。
                CHECK(slow.x > 10.0f);
            }
        }
    }
}

namespace
{
    using SDEngine::Quaternion;

    struct EventCounts
    {
        int enter = 0;
        int stay = 0;
        int exit = 0;
    };

    // Collider の組が a と b の知らせを数える。
    template <typename Event>
    void CountPair(std::span<const Event> events, const Guid& a, const Guid& b, EventCounts& counts)
    {
        for (const Event& event : events)
        {
            const bool is_pair =
                (event.collider_a == a && event.collider_b == b) || (event.collider_a == b && event.collider_b == a);
            if (!is_pair)
            {
                continue;
            }
            counts.enter += event.type == PhysicsEventType::Enter ? 1 : 0;
            counts.stay += event.type == PhysicsEventType::Stay ? 1 : 0;
            counts.exit += event.type == PhysicsEventType::Exit ? 1 : 0;
        }
    }

    // 1 フレーム進めて、その刻みの Trigger の知らせを数える。数えたあとに extra を呼ぶ。
    EventCounts RunTriggerFrame(WalkScene& walk, const Guid& a, const Guid& b, const Action& extra = nullptr)
    {
        EventCounts counts;
        walk.RunOnce(PHYSICS_STEP_SECONDS, [&](SystemContext& context) {
            CountPair(GetTriggerEvents(context.scene), a, b, counts);
            if (extra)
            {
                extra(context);
            }
        });
        return counts;
    }

    EventCounts RunCollisionFrame(WalkScene& walk, const Guid& a, const Guid& b, const Action& extra = nullptr)
    {
        EventCounts counts;
        walk.RunOnce(PHYSICS_STEP_SECONDS, [&](SystemContext& context) {
            CountPair(GetCollisionEvents(context.scene), a, b, counts);
            if (extra)
            {
                extra(context);
            }
        });
        return counts;
    }

    void Settle(WalkScene& walk, Entity entity)
    {
        static_cast<void>(walk.MoveOnce(entity, {0.0f, -1.0f, 0.0f}));
    }

    [[nodiscard]] bool HasNoSide(const CollisionSides& sides)
    {
        return !sides.sides && !sides.above && !sides.below;
    }

    [[nodiscard]] Rigidbody MakeBody(bool is_kinematic)
    {
        Rigidbody rigidbody;
        rigidbody.use_gravity = false;
        rigidbody.is_kinematic = is_kinematic;
        return rigidbody;
    }

    // 内蔵のメッシュだけを引く、本番の入口。表は空でよい。
    struct MeshLibrary
    {
        const SDEngine::Asset::AssetRegistry registry;
        SDEngine::PhysicsMeshLibrary library{registry, {}};
    };

    [[nodiscard]] SDEngine::AssetRef BuiltinRef(std::string_view name)
    {
        for (const SDEngine::Asset::BuiltinAssetInfo& info : SDEngine::Asset::BuiltinAssets::GetAssets())
        {
            if (info.name == name)
            {
                return SDEngine::AssetRef{.guid = SDEngine::Asset::BuiltinAssets::GetGuid().GetGuid(),
                                          .file_id = info.file_id};
            }
        }
        FAIL("no builtin mesh has this name");
        return {};
    }

    enum class Switch
    {
        Enabled,
        OwnActive,
        ParentActive,
    };

    enum class Place
    {
        Child,
        KinematicChild,
        Grandchild,
        Same,
        Apart,
    };
}

TEST_CASE("character control: hits are one per collider and side")
{
    MeshLibrary library;
    WalkScene walk;
    // 三角形の床（上の面が y = 0）と、三角形の壁（面が x = 1.5）。
    const Entity floor = walk.test.Create("Floor", {0.0f, 0.0f, 0.0f});
    MeshCollider floor_mesh;
    floor_mesh.mesh = BuiltinRef("Plane");
    floor.Add(floor_mesh);
    const Entity wall = walk.test.Create("Wall", {3.5f, 2.0f, 0.0f}, {}, {4.0f, 4.0f, 4.0f});
    MeshCollider wall_mesh;
    wall_mesh.mesh = BuiltinRef("Cube");
    wall.Add(wall_mesh);
    // 面が z = 0.6 の箱と、下の面が y = 2.18 の箱。同じ平面に並ぶ箱は、Jolt が 1 つしか返さないので、向きを分ける。
    const Entity side_box = walk.AddStaticBox("SideBox", {0.85f, 1.0f, 1.1f}, {1.0f, 2.0f, 1.0f});
    const Entity top_box = walk.AddStaticBox("TopBox", {0.85f, 2.68f, 0.0f}, {1.0f, 1.0f, 1.0f});
    const Entity player = walk.AddCharacter("Player", {0.85f, STANDING_Y, 0.0f});
    walk.test.Step();

    const CollisionSides sides = walk.MoveOnce(player, {0.2f, -0.2f, 0.2f});
    CHECK(sides.sides);
    CHECK(sides.below);
    // 三角形ごとではなく、Collider と当たった所ごとに 1 件。
    const auto check_hits = [&](std::initializer_list<Entity> targets) {
        const std::span<const CharacterHit> hits = walk.GetHits(player);
        for (const Entity target : targets)
        {
            CAPTURE(target.Read<EntityInfo>().name);
            CHECK(std::count_if(hits.begin(), hits.end(),
                                [&](const CharacterHit& hit) { return hit.collider == target.GetGuid(); }) == 1);
        }
        CHECK(hits.size() == targets.size());
        CHECK(std::is_sorted(hits.begin(), hits.end(),
                             [](const CharacterHit& a, const CharacterHit& b) { return a.collider < b.collider; }));
    };
    check_hits({floor, wall, side_box});

    // 上と横の Move では、前の床を残さず、上の箱が入る。
    const CollisionSides up_sides = walk.MoveOnce(player, {0.2f, 0.3f, 0.2f});
    CHECK(up_sides.sides);
    CHECK(up_sides.above);
    CHECK_FALSE(up_sides.below);
    check_hits({wall, side_box, top_box});

    // 何にも当たらない Move で、前の一覧を残さない。
    const CollisionSides free_sides = walk.MoveOnce(player, {-0.3f, 0.0f, -0.3f});
    CHECK(HasNoSide(free_sides));
    CHECK(walk.GetHits(player).empty());
}

TEST_CASE("character control: turning off and on enters again")
{
    for (const Switch target : {Switch::Enabled, Switch::OwnActive, Switch::ParentActive})
    {
        for (const bool casts_ray : {false, true})
        {
            CAPTURE(static_cast<int>(target));
            CAPTURE(casts_ray);
            WalkScene walk;
            const Entity trigger = walk.AddStaticBox("Trigger", {0.0f, 1.0f, 0.0f}, {2.0f, 2.0f, 2.0f}, true);
            const Entity parent = walk.test.Create("Parent", {0.0f, 0.0f, 0.0f});
            const Entity player = walk.test.CreateChild(parent, "Player", {0.0f, 1.0f, 0.0f});
            player.Add(CharacterController{});
            static_cast<void>(RunTriggerFrame(walk, player.GetGuid(), trigger.GetGuid()));
            REQUIRE(RunTriggerFrame(walk, player.GetGuid(), trigger.GetGuid()).stay == 1);

            const auto set = [&](bool value) {
                switch (target)
                {
                case Switch::Enabled:
                    player.Get<CharacterController>().enabled = value;
                    break;
                case Switch::OwnActive:
                    player.Get<EntityInfo>().is_active = value;
                    break;
                case Switch::ParentActive:
                    parent.Get<EntityInfo>().is_active = value;
                    break;
                }
            };
            set(false);
            if (casts_ray)
            {
                const auto hit = Raycast(walk.test.GetScene(), {-5.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f});
                CHECK((!hit.has_value() || hit->collider != player.GetGuid()));
            }
            set(true);
            const EventCounts next = RunTriggerFrame(walk, player.GetGuid(), trigger.GetGuid());
            CHECK(next.enter == 1);
            CHECK(next.stay == 1);
            CHECK(next.exit == 0);
        }
    }

    SUBCASE("turned off over a step")
    {
        WalkScene walk;
        const Entity trigger = walk.AddStaticBox("Trigger", {0.0f, 1.0f, 0.0f}, {2.0f, 2.0f, 2.0f}, true);
        const Entity player = walk.AddCharacter("Player", {0.0f, 1.0f, 0.0f});
        static_cast<void>(RunTriggerFrame(walk, player.GetGuid(), trigger.GetGuid()));
        REQUIRE(RunTriggerFrame(walk, player.GetGuid(), trigger.GetGuid()).stay == 1);
        const uint32_t body_count = walk.test.GetWorld().GetBodyCount();

        player.Get<CharacterController>().enabled = false;
        const EventCounts off = RunTriggerFrame(walk, player.GetGuid(), trigger.GetGuid());
        CHECK(off.enter + off.stay + off.exit == 0);
        CHECK(walk.test.GetWorld().GetBodyCount() == body_count - 1);

        player.Get<CharacterController>().enabled = true;
        const EventCounts on = RunTriggerFrame(walk, player.GetGuid(), trigger.GetGuid());
        CHECK(on.enter == 1);
        CHECK(walk.test.GetWorld().GetBodyCount() == body_count);
    }
    SUBCASE("a sleeping box")
    {
        WalkScene walk;
        static_cast<void>(walk.test.AddFloor());
        // 箱の面は x = 0.4。キャラクターの体（Radius の 0.8 倍）に触れる。
        const Entity box = walk.test.AddBox("Box", {0.9f, 0.5f, 0.0f});
        const Entity player = walk.AddCharacter("Player", {0.0f, STANDING_Y, 0.0f});
        EventCounts first;
        for (int frame = 0; frame < 2; ++frame)
        {
            const EventCounts counts = RunCollisionFrame(walk, player.GetGuid(), box.GetGuid());
            first.enter += counts.enter;
        }
        REQUIRE(first.enter == 1);
        RigidbodyControl(walk.test.GetScene(), box).Sleep();
        walk.test.Step(2);
        player.Get<CharacterController>().enabled = false;
        player.Get<CharacterController>().enabled = true;
        CHECK(RunCollisionFrame(walk, player.GetGuid(), box.GetGuid()).enter == 1);
    }
}

TEST_CASE("character control: a turned off character does not block")
{
    for (const bool turns_on_again : {false, true})
    {
        CAPTURE(turns_on_again);
        WalkScene walk;
        const Entity player = walk.AddCharacter("Player", {0.0f, 1.0f, 0.0f});
        const Entity other = walk.AddCharacter("Other", {2.0f, 1.0f, 0.0f});
        walk.test.Step();
        // 刻みをはさまないように、同じシステムの中で切り替えてから動かす。
        walk.RunOnce(PHYSICS_STEP_SECONDS, [&](SystemContext& context) {
            other.Get<CharacterController>().enabled = false;
            if (turns_on_again)
            {
                other.Get<CharacterController>().enabled = true;
            }
            static_cast<void>(CharacterControl(context.scene, player).Move({4.0f, 0.0f, 0.0f}));
        });
        if (turns_on_again)
        {
            CHECK(IsNear(walk.test.World(other).x - walk.test.World(player).x, 1.08f, 0.01f));
        }
        else
        {
            CHECK(IsNear(walk.test.World(player).x, 4.0f, 0.001f));
        }
    }
}

TEST_CASE("character control: a character over the body limit waits for a slot")
{
    constexpr int BODY_LIMIT = 10240;
    constexpr int ROW_LENGTH = 128;
    PhysicsLogCapture log;
    WalkScene walk;
    std::vector<Entity> boxes;
    boxes.reserve(BODY_LIMIT);
    for (int index = 0; index < BODY_LIMIT; ++index)
    {
        const Vector3 position{static_cast<float>(index % ROW_LENGTH) * 3.0f, -10.0f,
                               static_cast<float>(index / ROW_LENGTH) * 3.0f};
        boxes.push_back(walk.AddStaticBox("Box", position, {1.0f, 1.0f, 1.0f}));
    }
    const Entity first = walk.AddCharacter("First", {0.0f, 50.0f, 0.0f});
    const Entity second = walk.AddCharacter("Second", {0.0f, 50.0f, 10.0f});
    walk.test.Step(3);

    const Transform first_before = first.Read<Transform>();
    const Transform second_before = second.Read<Transform>();
    walk.RunOnce(PHYSICS_STEP_SECONDS, [&](SystemContext& context) {
        for (const Entity entity : {first, second})
        {
            CharacterControl control(context.scene, entity);
            CHECK(HasNoSide(control.Move({0.1f, 0.0f, 0.0f})));
            CHECK_FALSE(control.SimpleMove({0.1f, 0.0f, 0.0f}));
            CHECK(control.GetHits().empty());
        }
    });
    CHECK(IsSameBits(first.Read<Transform>().local_position, first_before.local_position));
    CHECK(IsSameBits(second.Read<Transform>().local_position, second_before.local_position));
    CHECK(log.errors.size() == 1);

    // 1 つ空くと、階層で先のキャラクターだけが体を持つ。
    walk.test.GetScene().DestroyEntity(boxes.back());
    walk.test.Step();
    walk.RunOnce(PHYSICS_STEP_SECONDS, [&](SystemContext& context) {
        static_cast<void>(CharacterControl(context.scene, first).Move({0.1f, 0.0f, 0.0f}));
        static_cast<void>(CharacterControl(context.scene, second).Move({0.1f, 0.0f, 0.0f}));
    });
    CHECK(IsNear(walk.test.World(first).x, 0.1f, 0.001f));
    CHECK(IsSameBits(second.Read<Transform>().local_position, second_before.local_position));
    CHECK(walk.test.GetWorld().GetBodyCount() == BODY_LIMIT);
}

TEST_CASE("character control: steady moves do not allocate")
{
    WalkScene walk;
    static_cast<void>(walk.test.AddFloor());
    static_cast<void>(walk.AddStaticBox("Wall", {3.0f, 1.0f, 0.0f}, {1.0f, 2.0f, 8.0f}));
    static_cast<void>(walk.AddStaticBox("Step", {-2.0f, 0.1f, 0.0f}, {1.0f, 0.2f, 8.0f}));
    static_cast<void>(walk.AddStaticBox("Trigger", {0.0f, 1.0f, 0.0f}, {1.0f, 2.0f, 8.0f}, true));
    static_cast<void>(walk.test.AddBox("Box", {0.0f, 0.5f, 6.0f}));
    const Entity mover = walk.AddCharacter("Mover", {0.0f, 1.5f, 0.0f});
    const Entity walker = walk.AddCharacter("Walker", {0.0f, 1.5f, 3.0f});
    int frame = 0;
    // 壁と段のあいだを行き来する。関数の入れ替えで確保しないように、1 回だけ入れる。
    walk.on_simulation = [&](SystemContext& context) {
        const float direction = (frame / 50) % 2 == 0 ? 1.0f : -1.0f;
        const float delta = context.time.delta_seconds;
        static_cast<void>(
            CharacterControl(context.scene, mover).Move({3.0f * direction * delta, -FALL_SPEED * delta, 0.0f}));
        static_cast<void>(CharacterControl(context.scene, walker).SimpleMove({3.0f * direction, 0.0f, 0.0f}));
        ++frame;
    };
    for (int index = 0; index < 100; ++index)
    {
        walk.test.RunFrame(PHYSICS_STEP_SECONDS);
    }
    const uint64_t before = GetThreadAllocationCount();
    for (int index = 0; index < 100; ++index)
    {
        walk.test.RunFrame(PHYSICS_STEP_SECONDS);
    }
    const uint64_t after = GetThreadAllocationCount();
    walk.on_simulation = nullptr;
#ifdef NDEBUG
    // Debug では、標準ライブラリの検査が確保するので、Release だけで数える。
    CHECK(after == before);
#else
    static_cast<void>(before);
    static_cast<void>(after);
#endif
}

TEST_CASE("character control: simple move keeps its speed in the air")
{
    const auto simple_move = [](WalkScene& walk, Entity entity, const Vector3& speed, float seconds) {
        bool is_grounded = false;
        walk.RunOnce(seconds, [&](SystemContext& context) {
            is_grounded = CharacterControl(context.scene, entity).SimpleMove(speed);
        });
        return is_grounded;
    };
    SUBCASE("started in the air")
    {
        WalkScene walk;
        const Entity player = walk.AddCharacter("Player", {0.0f, 50.0f, 0.0f});
        for (int frame = 0; frame < 10; ++frame)
        {
            CHECK_FALSE(simple_move(walk, player, {3.0f, 0.0f, 0.0f}, PHYSICS_STEP_SECONDS));
        }
        CHECK(IsNear(walk.test.World(player).x, 0.0f, 0.0f));
        CHECK(walk.test.World(player).y < 50.0f);
    }
    SUBCASE("walked off an edge")
    {
        WalkScene walk;
        static_cast<void>(walk.test.AddFloor());
        // 床の端は x = 10。
        const Entity player = walk.AddCharacter("Player", {9.5f, 1.5f, 0.0f});
        Settle(walk, player);
        REQUIRE(walk.IsGrounded(player));
        int frame = 0;
        while (frame < 60 && (walk.IsGrounded(player) || walk.test.World(player).x < 10.7f))
        {
            static_cast<void>(simple_move(walk, player, {3.0f, 0.0f, 0.0f}, PHYSICS_STEP_SECONDS));
            ++frame;
        }
        REQUIRE_FALSE(walk.IsGrounded(player));
        for (int index = 0; index < 5; ++index)
        {
            const Vector3 before = walk.test.World(player);
            CHECK_FALSE(simple_move(walk, player, {-1.0f, 0.0f, 2.0f}, PHYSICS_STEP_SECONDS));
            const Vector3 after = walk.test.World(player);
            // 空中では、床を離れたときの横の速さのまま動く。
            CHECK(IsNear(after.x - before.x, 3.0f * PHYSICS_STEP_SECONDS, 0.0001f));
            CHECK(IsNear(after.z, before.z, 0.00001f));
        }
        // 経過時間が 0 のフレームでは、動かない。
        const Vector3 before = walk.test.World(player);
        CHECK_FALSE(simple_move(walk, player, {3.0f, 0.0f, 0.0f}, 0.0f));
        CHECK(IsSameBits(walk.test.World(player), before));
    }
}

TEST_CASE("character control: simple move recovers from an unusable speed")
{
    const auto simple_move = [](WalkScene& walk, Entity entity, const Vector3& speed) {
        bool is_grounded = false;
        walk.RunOnce(PHYSICS_STEP_SECONDS, [&](SystemContext& context) {
            is_grounded = CharacterControl(context.scene, entity).SimpleMove(speed);
        });
        return is_grounded;
    };
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float infinity = std::numeric_limits<float>::infinity();
    PhysicsLogCapture log;
    WalkScene walk;
    static_cast<void>(walk.test.AddFloor());
    const Entity player = walk.AddCharacter("Player", {0.0f, 1.5f, 0.0f});
    Settle(walk, player);
    REQUIRE(walk.IsGrounded(player));
    const Vector3 start = walk.test.World(player);

    SUBCASE("a horizontal speed that is not a number")
    {
        for (const Vector3& speed : {Vector3{nan, 0.0f, 0.0f}, Vector3{0.0f, 0.0f, infinity}})
        {
            CHECK_FALSE(simple_move(walk, player, speed));
            CHECK_FALSE(walk.IsGrounded(player));
            CHECK(IsSameBits(walk.test.World(player), start));
        }
        CHECK(log.Count("CharacterControl:") == 1);
        // 1 回目は床に触れるだけ。2 回目から、渡した速さで動く。
        static_cast<void>(simple_move(walk, player, {3.0f, 0.0f, 0.0f}));
        CHECK(IsNear(walk.test.World(player).x, start.x, 0.0001f));
        static_cast<void>(simple_move(walk, player, {3.0f, 0.0f, 0.0f}));
        static_cast<void>(simple_move(walk, player, {3.0f, 0.0f, 0.0f}));
        CHECK(IsNear(walk.test.World(player).x - start.x, 0.12f, 0.001f));
    }
    SUBCASE("only y is not a number")
    {
        for (int frame = 0; frame < 3; ++frame)
        {
            static_cast<void>(simple_move(walk, player, {3.0f, nan, 0.0f}));
        }
        CHECK(IsNear(walk.test.World(player).x - start.x, 0.18f, 0.001f));
        CHECK(log.Count("CharacterControl:") == 0);
    }
}

TEST_CASE("character control: fixed update uses the step time")
{
    Action on_fixed_update;
    PhysicsTestScene test({SystemDesc{
        .name = "CharacterFixedUpdateTestSystem",
        .timing = SDEngine::FrameTiming::FixedUpdate,
        .factory = [&]() -> std::unique_ptr<ISystem> { return std::make_unique<ActionSystem>(on_fixed_update); }}});
    static_cast<void>(test.AddFloor());
    const Entity player = test.Create("Player", {0.0f, 1.5f, 0.0f});
    player.Add(CharacterController{});
    on_fixed_update = [&](SystemContext& context) {
        static_cast<void>(CharacterControl(context.scene, player).Move({0.0f, -1.0f, 0.0f}));
    };
    test.Step();
    REQUIRE(CharacterControl(test.GetScene(), player).IsGrounded());
    const float start_x = test.World(player).x;
    int call_count = 0;
    on_fixed_update = [&](SystemContext& context) {
        static_cast<void>(CharacterControl(context.scene, player).SimpleMove({3.0f, 0.0f, 0.0f}));
        ++call_count;
    };
    // 3 刻み分と少しのフレーム。フレームの時間（0.061 秒）ではなく、刻みの時間で動く。
    test.RunFrame(0.061f);
    on_fixed_update = nullptr;
    REQUIRE(call_count == 3);
    CHECK(IsNear(test.World(player).x - start_x, 3.0f * PHYSICS_STEP_SECONDS * 3.0f, 0.001f));
}

TEST_CASE("character control: layers and triggers")
{
    constexpr float BLOCKED_X = 2.5f - 0.58f;
    constexpr uint32_t PLAYER_LAYER = 8;
    constexpr uint32_t WALL_LAYER = 9;
    const auto cut = [](WalkScene& walk, bool cuts_both) {
        SDEngine::Asset::PhysicsManagerSettings settings;
        settings.layer_collision_matrix[PLAYER_LAYER] &= ~(1u << WALL_LAYER);
        if (cuts_both)
        {
            settings.layer_collision_matrix[WALL_LAYER] &= ~(1u << PLAYER_LAYER);
        }
        walk.test.GetRunner().SetPhysicsSettings(settings);
    };
    WalkScene walk;
    // 壁の面は x = 2.5。
    const Entity player = walk.AddCharacter("Player", {0.0f, 1.0f, 0.0f});
    player.Get<EntityInfo>().layer = PLAYER_LAYER;

    SUBCASE("a wall of a layer that is cut")
    {
        cut(walk, true);
        const Entity wall = walk.AddStaticBox("Wall", {3.0f, 1.0f, 0.0f}, {1.0f, 2.0f, 4.0f});
        wall.Get<EntityInfo>().layer = WALL_LAYER;
        walk.test.Step();
        static_cast<void>(walk.MoveOnce(player, {5.0f, 0.0f, 0.0f}));
        CHECK(IsNear(walk.test.World(player).x, 5.0f, 0.001f));
    }
    SUBCASE("only one bit is cut")
    {
        cut(walk, false);
        const Entity wall = walk.AddStaticBox("Wall", {3.0f, 1.0f, 0.0f}, {1.0f, 2.0f, 4.0f});
        wall.Get<EntityInfo>().layer = WALL_LAYER;
        walk.test.Step();
        static_cast<void>(walk.MoveOnce(player, {5.0f, 0.0f, 0.0f}));
        CHECK(IsNear(walk.test.World(player).x, 5.0f, 0.001f));
    }
    SUBCASE("a trigger wall")
    {
        static_cast<void>(walk.AddStaticBox("Wall", {3.0f, 1.0f, 0.0f}, {1.0f, 2.0f, 4.0f}, true));
        walk.test.Step();
        static_cast<void>(walk.MoveOnce(player, {5.0f, 0.0f, 0.0f}));
        CHECK(IsNear(walk.test.World(player).x, 5.0f, 0.001f));
    }
    SUBCASE("a character of a layer that is cut")
    {
        cut(walk, true);
        const Entity other = walk.AddCharacter("Other", {3.0f, 1.0f, 0.0f});
        other.Get<EntityInfo>().layer = WALL_LAYER;
        walk.test.Step();
        static_cast<void>(walk.MoveOnce(player, {5.0f, 0.0f, 0.0f}));
        CHECK(IsNear(walk.test.World(player).x, 5.0f, 0.001f));
    }
    SUBCASE("the own layer changes while playing")
    {
        cut(walk, true);
        player.Get<EntityInfo>().layer = 0;
        const Entity wall = walk.AddStaticBox("Wall", {3.0f, 1.0f, 0.0f}, {1.0f, 2.0f, 4.0f});
        wall.Get<EntityInfo>().layer = WALL_LAYER;
        walk.test.Step();
        // 組を切っていないレイヤーでは当たる。
        static_cast<void>(walk.MoveOnce(player, {5.0f, 0.0f, 0.0f}));
        CHECK(IsNear(walk.test.World(player).x, BLOCKED_X, 0.01f));
        // 変えたすぐあとの Move から、新しいレイヤーで調べる。
        walk.RunOnce(PHYSICS_STEP_SECONDS, [&](SystemContext& context) {
            player.Get<EntityInfo>().layer = PLAYER_LAYER;
            static_cast<void>(CharacterControl(context.scene, player).Move({3.0f, 0.0f, 0.0f}));
        });
        CHECK(IsNear(walk.test.World(player).x, BLOCKED_X + 3.0f, 0.01f));
        // 戻すと当たる。
        walk.RunOnce(PHYSICS_STEP_SECONDS, [&](SystemContext& context) {
            player.Get<EntityInfo>().layer = 0;
            static_cast<void>(CharacterControl(context.scene, player).Move({-5.0f, 0.0f, 0.0f}));
        });
        CHECK(IsNear(walk.test.World(player).x, 3.5f + 0.58f, 0.01f));
    }
}

TEST_CASE("character control: parents and scale")
{
    SUBCASE("a rotated and scaled parent")
    {
        WalkScene walk;
        const Entity parent =
            walk.test.Create("Parent", {1.0f, 2.0f, 3.0f}, AxisAngle({0.0f, 1.0f, 0.0f}, 90.0f), {2.0f, 2.0f, 2.0f});
        const Entity player = walk.test.CreateChild(parent, "Player", {0.0f, 5.0f, 0.0f});
        player.Add(CharacterController{});
        walk.test.Step();
        const Vector3 start = walk.test.World(player);
        static_cast<void>(walk.MoveOnce(player, {0.3f, 0.2f, 0.1f}));
        const Vector3 end = walk.test.World(player);
        CHECK(IsNear(Vector3{end.x - start.x, end.y - start.y, end.z - start.z}, {0.3f, 0.2f, 0.1f}, 0.001f));
    }
    SUBCASE("an own scale and a center")
    {
        WalkScene walk;
        static_cast<void>(walk.test.AddFloor());
        const Entity player = walk.test.Create("Player", {0.0f, 2.0f, 0.0f}, {}, {2.0f, 3.0f, 1.0f});
        CharacterController controller;
        controller.center = {0.0f, 1.0f, 0.0f};
        player.Add(controller);
        walk.test.Step();
        static_cast<void>(walk.MoveOnce(player, {0.0f, -5.0f, 0.0f}));
        // Radius は 0.5 × 2、Height は 2 × 3、Center は (0, 3, 0)。足元はエンティティの位置になる。
        // 床との間は、拡大を掛けない Skin Width。
        const float y = walk.test.World(player).y;
        CHECK(IsNear(y, 0.08f, 0.005f));
        walk.RunOnce(PHYSICS_STEP_SECONDS, [&](SystemContext& context) {
            const auto top = Raycast(context.scene, {0.0f, 20.0f, 0.0f}, {0.0f, -1.0f, 0.0f});
            REQUIRE(top.has_value());
            CHECK(top->collider == player.GetGuid());
            CHECK(IsNear(top->point.y, y + 3.0f + 0.8f * 3.0f, 0.005f));
            const auto side = Raycast(context.scene, {-15.0f, y + 3.0f, 0.0f}, {1.0f, 0.0f, 0.0f});
            REQUIRE(side.has_value());
            CHECK(side->collider == player.GetGuid());
            CHECK(IsNear(side->point.x, -0.8f, 0.005f));
        });
    }
    SUBCASE("a rotation around z")
    {
        WalkScene walk;
        const Entity player =
            walk.test.Create("Player", {0.0f, 0.0f, 0.0f}, AxisAngle({0.0f, 0.0f, 1.0f}, 90.0f), {2.0f, 3.0f, 1.0f});
        CharacterController controller;
        controller.center = {1.0f, 0.5f, 0.0f};
        player.Add(controller);
        walk.test.Step();
        walk.RunOnce(PHYSICS_STEP_SECONDS, [&](SystemContext& context) {
            // 中心は、Center に拡大と回転を掛けた (-1.5, 2, 0)。
            const auto top = Raycast(context.scene, {-1.5f, 30.0f, 0.0f}, {0.0f, -1.0f, 0.0f});
            const auto bottom = Raycast(context.scene, {-1.5f, -30.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
            const auto left = Raycast(context.scene, {-30.0f, 2.0f, 0.0f}, {1.0f, 0.0f, 0.0f});
            const auto right = Raycast(context.scene, {30.0f, 2.0f, 0.0f}, {-1.0f, 0.0f, 0.0f});
            REQUIRE(top.has_value());
            REQUIRE(bottom.has_value());
            REQUIRE(left.has_value());
            REQUIRE(right.has_value());
            CHECK(IsNear((top->point.y + bottom->point.y) * 0.5f, 2.0f, 0.001f));
            CHECK(IsNear((left->point.x + right->point.x) * 0.5f, -1.5f, 0.001f));
            // カプセルは、回転しても Y に立つ。
            CHECK(top->point.y - bottom->point.y > right->point.x - left->point.x);
        });
    }
}

TEST_CASE("character control: a step pushes an own dynamic child")
{
    for (const bool moves : {false, true})
    {
        Vector3 child_end;
        Vector3 grandchild_end;
        Vector3 apart_end;
        for (const Place place : {Place::Child, Place::Grandchild, Place::Apart})
        {
            CAPTURE(moves);
            CAPTURE(static_cast<int>(place));
            WalkScene walk;
            const Entity player = walk.AddCharacter("Player", {0.0f, 1.0f, 0.0f});
            Entity holder = player;
            if (place == Place::Grandchild)
            {
                holder = walk.test.CreateChild(player, "Middle", {0.0f, 0.0f, 0.0f});
            }
            const Entity box = place == Place::Apart ? walk.test.Create("Box", {0.4f, 1.0f, 0.0f})
                                                     : walk.test.CreateChild(holder, "Box", {0.4f, 0.0f, 0.0f});
            BoxCollider collider;
            collider.size = {0.5f, 0.5f, 0.5f};
            box.Add(collider);
            box.Add(MakeBody(false));

            EventCounts total;
            for (int frame = 0; frame < 10; ++frame)
            {
                const EventCounts counts =
                    RunCollisionFrame(walk, player.GetGuid(), box.GetGuid(), [&](SystemContext& context) {
                        if (moves)
                        {
                            // 箱のずれと直交する向きに歩く。箱に押し返されると、x が動く。
                            static_cast<void>(CharacterControl(context.scene, player).Move({0.0f, 0.0f, 0.01f}));
                        }
                    });
                total.enter += counts.enter;
                if (frame == 0)
                {
                    // 自分の子でも、刻みでは体どうしとして押す。
                    CHECK(walk.test.World(box).x > 0.4f);
                    CHECK(walk.test.GetVelocity(box).linear.x > 0.0f);
                }
            }
            CHECK(total.enter == 1);
            // 重なった Dynamic の箱は、キャラクターを押し返さない。
            CHECK(IsNear(walk.test.World(player).x, 0.0f, 0.001f));
            CHECK(IsNear(walk.test.World(player).z, moves ? 0.1f : 0.0f, 0.001f));
            CHECK(IsNear(walk.test.World(player).y, 1.0f, 0.001f));
            (place == Place::Child        ? child_end
             : place == Place::Grandchild ? grandchild_end
                                          : apart_end) = walk.test.World(box);
        }
        if (!moves)
        {
            CHECK(IsNear(child_end, apart_end, 0.001f));
            CHECK(IsNear(grandchild_end, apart_end, 0.001f));
        }
    }
}

TEST_CASE("character control: a stopped dynamic box blocks the move")
{
    // Dynamic の体は、0.8 倍のカプセルに当たって止まる。その面は、Move が調べる元の大きさの内側にある。
    SUBCASE("at the side")
    {
        WalkScene walk;
        const Entity player = walk.AddCharacter("Player", {0.0f, 1.0f, 0.0f});
        const Entity box = walk.test.Create("Box", {2.0f, 1.0f, 0.0f});
        BoxCollider collider;
        collider.size = {0.5f, 0.5f, 0.5f};
        box.Add(collider);
        box.Add(MakeBody(false));
        walk.test.Step();
        walk.test.SetVelocity(box, {-1.0f, 0.0f, 0.0f});
        walk.test.Step(100);
        const Vector3 stopped = walk.test.World(box);
        // 箱の面は、中心から 0.4。
        REQUIRE(IsNear(stopped.x, 0.65f, 0.03f));
        for (int frame = 0; frame < 25; ++frame)
        {
            const CollisionSides sides = walk.MoveOnce(player, {0.04f, 0.0f, 0.0f});
            CAPTURE(frame);
            CHECK(sides.sides);
            CHECK(HasHit(walk.GetHits(player), box.GetGuid()));
        }
        CHECK(IsNear(walk.test.World(box), stopped, 0.001f));
        CHECK(IsNear(walk.test.World(player).x, 0.0f, 0.001f));
    }
    SUBCASE("under the feet")
    {
        WalkScene walk;
        const Entity player = walk.AddCharacter("Player", {0.0f, 1.0f, 0.0f});
        const Entity floor = walk.test.Create("Floor", {0.0f, -1.0f, 0.0f});
        BoxCollider collider;
        collider.size = {4.0f, 0.5f, 4.0f};
        floor.Add(collider);
        floor.Add(MakeBody(false));
        walk.test.Step();
        walk.test.SetVelocity(floor, {0.0f, 1.0f, 0.0f});
        walk.test.Step(100);
        const Vector3 stopped = walk.test.World(floor);
        // 床の上の面は、中心から 0.8 下。
        REQUIRE(IsNear(stopped.y, -0.05f, 0.03f));
        for (int frame = 0; frame < 25; ++frame)
        {
            // 横の動きでは床を外す。そのあとの下の動きで、床を通り抜けない。
            const CollisionSides sides = walk.MoveOnce(player, {frame % 2 == 0 ? 0.0f : 0.01f, -0.06f, 0.0f});
            CAPTURE(frame);
            CHECK(sides.below);
            CHECK(HasHit(walk.GetHits(player), floor.GetGuid()));
        }
        CHECK(IsNear(walk.test.World(floor), stopped, 0.001f));
        CHECK(IsNear(walk.test.World(player).y, 1.0f, 0.001f));
    }
}

namespace
{
    // 重力なしの Dynamic の箱を x の正の側から当てて、面が中心から 0.4 の所で止める。そこから motion の Move を
    // count 回呼ぶ。毎回、渡した分だけ動くことを見る。床があるときは、下へは動かない。
    void CheckMovesBesideStoppedBox(const Vector3& motion, int count, bool has_floor)
    {
        CAPTURE(motion.x);
        CAPTURE(motion.y);
        CAPTURE(motion.z);
        CAPTURE(has_floor);
        WalkScene walk;
        if (has_floor)
        {
            static_cast<void>(walk.test.AddFloor());
        }
        const float height = has_floor ? STANDING_Y : 1.0f;
        const Entity player = walk.AddCharacter("Player", {0.0f, height, 0.0f});
        const Entity box = walk.test.Create("Box", {2.0f, height, 0.0f});
        BoxCollider collider;
        collider.size = {0.5f, 0.5f, 0.5f};
        box.Add(collider);
        box.Add(MakeBody(false));
        walk.test.Step();
        walk.test.SetVelocity(box, {-1.0f, 0.0f, 0.0f});
        walk.test.Step(100);
        REQUIRE(IsNear(walk.test.World(box).x, 0.65f, 0.03f));
        Vector3 expected = walk.test.World(player);
        for (int frame = 0; frame < count; ++frame)
        {
            static_cast<void>(walk.MoveOnce(player, motion));
            expected.x += motion.x;
            expected.y += has_floor ? 0.0f : motion.y;
            expected.z += motion.z;
            CAPTURE(frame);
            REQUIRE(IsNear(walk.test.World(player), expected, 0.001f));
        }
    }
}

TEST_CASE("character control: walking away from a stopped dynamic box is not blocked")
{
    for (const float distance : {0.02f, 0.03f, 0.04f, 0.05f, 0.06f})
    {
        CheckMovesBesideStoppedBox({-distance, -0.06f, 0.0f}, 60, true);
        CheckMovesBesideStoppedBox({-distance, 0.0f, 0.0f}, 60, false);
    }
}

TEST_CASE("character control: a dynamic box at the side does not hold the fall")
{
    // 箱から離れる向きと、箱と直交する向き。
    CheckMovesBesideStoppedBox({-0.04f, -0.06f, 0.0f}, 20, false);
    CheckMovesBesideStoppedBox({0.0f, -0.04f, 0.05f}, 20, false);
    CheckMovesBesideStoppedBox({0.0f, -0.06f, 0.0f}, 20, false);
}

TEST_CASE("character control: a body that hits a character at speed does not bounce")
{
    // Bounciness は既定の 0。
    SUBCASE("from the side")
    {
        for (const float speed : {1.0f, 5.0f, 8.0f, 10.0f})
        {
            CAPTURE(speed);
            WalkScene walk;
            const Entity player = walk.AddCharacter("Player", {0.0f, 1.0f, 0.0f});
            const Entity ball = walk.test.Create("Ball", {3.0f, 1.0f, 0.0f});
            SphereCollider collider;
            collider.radius = 0.25f;
            ball.Add(collider);
            ball.Add(MakeBody(false));
            walk.test.Step();
            walk.test.SetVelocity(ball, {-speed, 0.0f, 0.0f});
            for (int frame = 0; frame < 200; ++frame)
            {
                walk.test.Step();
                CAPTURE(frame);
                REQUIRE(walk.test.GetVelocity(ball).linear.x < 0.001f);
            }
            // 球の面は、中心から 0.4 の近くで止まる。
            CHECK(IsNear(walk.test.World(ball).x, 0.65f, 0.1f));
            CHECK(IsNear(walk.test.World(player), Vector3{0.0f, 1.0f, 0.0f}, 0.001f));
        }
    }
    SUBCASE("from above")
    {
        WalkScene walk;
        const Entity player = walk.AddCharacter("Player", {0.0f, 1.0f, 0.0f});
        const Entity ball = walk.test.Create("Ball", {0.0f, 6.0f, 0.0f});
        SphereCollider collider;
        collider.radius = 0.25f;
        ball.Add(collider);
        ball.Add(Rigidbody{});
        // 頭に当たったあとは横へ転がり落ちる。当たるまでと、当たった刻みの近くを見る。
        for (int frame = 0; frame < 60; ++frame)
        {
            walk.test.Step();
            CAPTURE(frame);
            REQUIRE(walk.test.GetVelocity(ball).linear.y < 0.001f);
        }
    }
}

TEST_CASE("character control: an overlapping dynamic box leaves as measured")
{
    for (const bool moves : {false, true})
    {
        CAPTURE(moves);
        WalkScene walk;
        const Entity player = walk.AddCharacter("Player", {0.0f, 1.0f, 0.0f});
        const Entity box = walk.test.Create("Box", {0.4f, 1.0f, 0.0f});
        BoxCollider collider;
        collider.size = {0.5f, 0.5f, 0.5f};
        box.Add(collider);
        box.Add(MakeBody(false));
        walk.RunOnce(PHYSICS_STEP_SECONDS, [&](SystemContext& context) {
            if (moves)
            {
                static_cast<void>(CharacterControl(context.scene, player).Move({0.0f, 0.0f, 0.0f}));
            }
        });
        // 1 刻みで 0.2 押し出され、離れる向きに 1.2 の速度が付く。
        CHECK(IsNear(walk.test.World(box).x, 0.6f, 0.005f));
        CHECK(IsNear(walk.test.GetVelocity(box).linear.x, 1.2f, 0.005f));
        CHECK(IsNear(walk.test.World(player), Vector3{0.0f, 1.0f, 0.0f}, 0.001f));
        // 離れたあとは、付いた速度のまま進む。
        walk.test.Step(60);
        CHECK(walk.test.World(box).x > 1.0f);
        CHECK(walk.test.GetVelocity(box).linear.x > 0.0f);
    }
}

TEST_CASE("character control: a frozen position is not pushed out")
{
    enum class Frozen
    {
        X,
        XAside,
        All,
    };
    for (const Frozen frozen : {Frozen::X, Frozen::XAside, Frozen::All})
    {
        CAPTURE(static_cast<int>(frozen));
        WalkScene walk;
        const Entity player = walk.AddCharacter("Player", {0.0f, 1.0f, 0.0f});
        const Vector3 start = frozen == Frozen::XAside ? Vector3{0.3f, 1.0f, 0.3f} : Vector3{0.4f, 1.0f, 0.0f};
        const Entity box = walk.test.Create("Box", start);
        BoxCollider collider;
        collider.size = {0.5f, 0.5f, 0.5f};
        box.Add(collider);
        Rigidbody rigidbody = MakeBody(false);
        rigidbody.freeze_position_x = true;
        if (frozen == Frozen::All)
        {
            rigidbody.freeze_position_y = true;
            rigidbody.freeze_position_z = true;
            rigidbody.freeze_rotation_x = true;
            rigidbody.freeze_rotation_y = true;
            rigidbody.freeze_rotation_z = true;
        }
        box.Add(rigidbody);
        for (int frame = 0; frame < 10; ++frame)
        {
            walk.test.Step();
            CAPTURE(frame);
            REQUIRE(IsNear(walk.test.World(box).x, start.x, 0.001f));
            if (frozen == Frozen::All)
            {
                REQUIRE(IsNear(walk.test.World(box), start, 0.001f));
            }
        }
        if (frozen == Frozen::XAside)
        {
            // 固定していない軸には、押し出される。
            CHECK(walk.test.World(box).z > start.z + 0.1f);
        }
        CHECK(IsNear(walk.test.World(player), Vector3{0.0f, 1.0f, 0.0f}, 0.001f));
    }
}

TEST_CASE("character control: a pushed out body does not enter a static body")
{
    SUBCASE("a small ball on a thin floor")
    {
        WalkScene walk;
        static_cast<void>(walk.AddStaticBox("Floor", {0.0f, -0.05f, 0.0f}, {20.0f, 0.1f, 20.0f}));
        const Entity player = walk.AddCharacter("Player", {0.0f, 5.0f, 0.0f});
        const Entity ball = walk.test.Create("Ball", {0.0f, 0.1f, 0.0f});
        SphereCollider collider;
        collider.radius = 0.1f;
        ball.Add(collider);
        ball.Add(Rigidbody{});
        walk.test.Step(20);
        REQUIRE(IsNear(walk.test.World(ball).y, 0.1f, 0.03f));
        // キャラクターの体の下の端を、球の中心に重ねる。押し出す向きは下になる。
        walk.test.Local(player).local_position = {0.0f, 0.9f, 0.0f};
        for (int frame = 0; frame < 50; ++frame)
        {
            walk.test.Step();
            CAPTURE(frame);
            // 球の中心が、床の面より下へ入らない。
            REQUIRE(walk.test.World(ball).y > 0.05f);
        }
    }
    SUBCASE("a box next to a thin wall")
    {
        WalkScene walk;
        // 壁の面は x = 0.8。箱との間は 0.05。
        static_cast<void>(walk.AddStaticBox("Wall", {0.85f, 1.0f, 0.0f}, {0.1f, 2.0f, 2.0f}));
        static_cast<void>(walk.AddCharacter("Player", {0.0f, 1.0f, 0.0f}));
        const Entity box = walk.test.Create("Box", {0.5f, 1.0f, 0.0f});
        BoxCollider collider;
        collider.size = {0.5f, 0.5f, 0.5f};
        box.Add(collider);
        box.Add(MakeBody(false));
        for (int frame = 0; frame < 50; ++frame)
        {
            walk.test.Step();
            CAPTURE(frame);
            // はさまれた箱は、Jolt がキャラクターと壁の両方へ少しずつめり込ませる。箱の面は、壁の厚みの
            // 半分（x = 0.85）を越えない。
            REQUIRE(walk.test.World(box).x < 0.6f);
        }
    }
    SUBCASE("a box on a floor is pushed along the floor")
    {
        WalkScene walk;
        static_cast<void>(walk.test.AddFloor());
        static_cast<void>(walk.AddCharacter("Player", {0.0f, 1.0f, 0.0f}));
        const Entity box = walk.test.Create("Box", {3.0f, 0.75f, 0.0f});
        BoxCollider collider;
        collider.size = {0.5f, 1.5f, 0.5f};
        box.Add(collider);
        box.Add(Rigidbody{});
        walk.test.Step(20);
        walk.test.Local(box).local_position.x = 0.4f;
        walk.test.Step();
        CHECK(IsNear(walk.test.World(box).x, 0.6f, 0.01f));
        CHECK(IsNear(walk.test.World(box).y, 0.75f, 0.03f));
    }
}

TEST_CASE("character control: one dynamic body with a floor and a wall holds on both")
{
    WalkScene walk;
    // 床の上の面は y = 0、壁の面は x = 1。どちらも 1 つの Dynamic の体にある。
    const Entity cart = walk.test.Create("Cart", {0.0f, 0.0f, 0.0f});
    BoxCollider floor;
    floor.center = {0.0f, -0.1f, 0.0f};
    floor.size = {4.0f, 0.2f, 4.0f};
    cart.Add(floor);
    cart.Add(MakeBody(false));
    const Entity wall = walk.test.CreateChild(cart, "Wall", {1.5f, 1.0f, 0.0f});
    BoxCollider wall_collider;
    wall_collider.size = {1.0f, 2.0f, 4.0f};
    wall.Add(wall_collider);
    const Entity player = walk.AddCharacter("Player", {0.0f, 3.0f, 0.0f});
    walk.test.Step();
    static_cast<void>(walk.MoveOnce(player, {0.0f, -5.0f, 0.0f}));
    static_cast<void>(walk.MoveOnce(player, {2.0f, 0.0f, 0.0f}));
    const Vector3 stopped = walk.test.World(player);
    REQUIRE(IsNear(stopped, Vector3{1.0f - 0.58f, STANDING_Y, 0.0f}, 0.01f));
    // 床と壁を、Skin Width の内側へ 0.03 入れる。
    walk.test.Local(cart).local_position = {-0.03f, 0.03f, 0.0f};
    walk.test.Step();
    REQUIRE(IsNear(walk.test.World(cart), Vector3{-0.03f, 0.03f, 0.0f}, 0.001f));
    for (const Vector3& motion : {Vector3{0.0f, -0.5f, 0.0f}, Vector3{0.5f, -0.5f, 0.0f}, Vector3{0.5f, 0.0f, 0.0f},
                                  Vector3{0.0f, -0.5f, 0.0f}})
    {
        CAPTURE(motion.x);
        CAPTURE(motion.y);
        const CollisionSides sides = walk.MoveOnce(player, motion);
        CHECK(sides.below == (motion.y < 0.0f));
        CHECK(sides.sides == (motion.x > 0.0f));
        REQUIRE(IsNear(walk.test.World(player), stopped, 0.01f));
        CHECK(IsNear(walk.test.World(cart), Vector3{-0.03f, 0.03f, 0.0f}, 0.001f));
    }
}

TEST_CASE("character control: own triggers report every step")
{
    for (const Place place : {Place::Child, Place::KinematicChild, Place::Grandchild, Place::Same, Place::Apart})
    {
        for (const bool moves : {false, true})
        {
            for (const bool adds_character_last : {false, true})
            {
                CAPTURE(static_cast<int>(place));
                CAPTURE(moves);
                CAPTURE(adds_character_last);
                WalkScene walk;
                const Entity player = walk.test.Create("Player", {0.0f, 1.0f, 0.0f});
                if (!adds_character_last)
                {
                    player.Add(CharacterController{});
                }
                Entity holder = player;
                if (place == Place::Child || place == Place::KinematicChild)
                {
                    holder = walk.test.CreateChild(player, "Trigger", {0.0f, 0.0f, 0.0f});
                }
                else if (place == Place::Grandchild)
                {
                    const Entity middle = walk.test.CreateChild(player, "Middle", {0.0f, 0.0f, 0.0f});
                    holder = walk.test.CreateChild(middle, "Trigger", {0.0f, 0.0f, 0.0f});
                }
                else if (place == Place::Apart)
                {
                    holder = walk.test.Create("Trigger", {0.0f, 1.0f, 0.0f});
                }
                BoxCollider collider;
                collider.is_trigger = true;
                holder.Add(collider);
                if (place == Place::KinematicChild)
                {
                    holder.Add(MakeBody(true));
                }
                if (adds_character_last)
                {
                    player.Add(CharacterController{});
                }

                EventCounts total;
                for (int frame = 0; frame < 10; ++frame)
                {
                    const EventCounts counts =
                        RunTriggerFrame(walk, player.GetGuid(), holder.GetGuid(), [&](SystemContext& context) {
                            if (moves)
                            {
                                static_cast<void>(CharacterControl(context.scene, player).Move({0.01f, 0.0f, 0.0f}));
                            }
                        });
                    total.enter += counts.enter;
                    total.stay += counts.stay;
                    total.exit += counts.exit;
                }
                CHECK(total.enter == 1);
                CHECK(total.stay == 10);
                CHECK(total.exit == 0);
                // Trigger に押されない。
                CHECK(IsNear(walk.test.World(player).x, moves ? 0.1f : 0.0f, 0.001f));
                CHECK(IsNear(walk.test.World(player).y, 1.0f, 0.001f));

                holder.Get<BoxCollider>().center = {5.0f, 0.0f, 0.0f};
                const EventCounts apart = RunTriggerFrame(walk, player.GetGuid(), holder.GetGuid());
                CHECK(apart.exit == 1);
                CHECK(apart.enter == 0);
            }
        }
    }
}

TEST_CASE("character control: own children do not block")
{
    constexpr float BLOCKED_X = 2.5f - 0.58f;
    const auto add_box = [](WalkScene& walk, Entity parent, const Vector3& position, const Vector3& size) {
        const Entity entity = walk.test.CreateChild(parent, "Box", position);
        BoxCollider collider;
        collider.size = size;
        entity.Add(collider);
        return entity;
    };
    for (const Place place : {Place::Child, Place::KinematicChild, Place::Grandchild})
    {
        CAPTURE(static_cast<int>(place));
        WalkScene walk;
        static_cast<void>(walk.test.AddFloor());
        const Entity player = walk.AddCharacter("Player", {0.0f, 3.0f, 0.0f});
        const Entity holder =
            place == Place::Grandchild ? walk.test.CreateChild(player, "Middle", {0.0f, 0.0f, 0.0f}) : player;
        // 前と、足の下の箱。
        const Entity front = add_box(walk, holder, {1.2f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f});
        const Entity under = add_box(walk, holder, {0.0f, -1.6f, 0.0f}, {1.0f, 1.0f, 1.0f});
        if (place == Place::KinematicChild)
        {
            front.Add(MakeBody(true));
            under.Add(MakeBody(true));
        }
        walk.test.Step();
        static_cast<void>(walk.MoveOnce(player, {0.0f, -5.0f, 0.0f}));
        CHECK(IsNear(walk.test.World(player).y, STANDING_Y, 0.01f));
        static_cast<void>(walk.MoveOnce(player, {2.0f, 0.0f, 0.0f}));
        CHECK(IsNear(walk.test.World(player).x, 2.0f, 0.001f));
    }

    SUBCASE("a parent blocks")
    {
        WalkScene walk;
        const Entity parent = walk.test.Create("Parent", {0.0f, 0.0f, 0.0f});
        BoxCollider wall;
        wall.center = {3.0f, 1.0f, 0.0f};
        wall.size = {1.0f, 2.0f, 4.0f};
        parent.Add(wall);
        const Entity player = walk.test.CreateChild(parent, "Player", {0.0f, 1.0f, 0.0f});
        player.Add(CharacterController{});
        walk.test.Step();
        static_cast<void>(walk.MoveOnce(player, {5.0f, 0.0f, 0.0f}));
        CHECK(IsNear(walk.test.World(player).x, BLOCKED_X, 0.01f));
    }
    SUBCASE("a sibling blocks")
    {
        WalkScene walk;
        const Entity parent = walk.test.Create("Parent", {0.0f, 0.0f, 0.0f});
        const Entity player = walk.test.CreateChild(parent, "Player", {0.0f, 1.0f, 0.0f});
        player.Add(CharacterController{});
        static_cast<void>(add_box(walk, parent, {3.0f, 1.0f, 0.0f}, {1.0f, 2.0f, 4.0f}));
        walk.test.Step();
        static_cast<void>(walk.MoveOnce(player, {5.0f, 0.0f, 0.0f}));
        CHECK(IsNear(walk.test.World(player).x, BLOCKED_X, 0.01f));
    }
    SUBCASE("a child character blocks")
    {
        WalkScene walk;
        const Entity player = walk.AddCharacter("Player", {0.0f, 1.0f, 0.0f});
        const Entity child = walk.test.CreateChild(player, "Child", {3.0f, 0.0f, 0.0f});
        child.Add(CharacterController{});
        walk.test.Step();
        static_cast<void>(walk.MoveOnce(player, {5.0f, 0.0f, 0.0f}));
        // 止まった所は、相手の中心の手前 1.08。
        CHECK(IsNear(walk.test.World(player).x, 3.0f - 1.08f, 0.01f));
    }
    SUBCASE("a kinematic parent holds every box in one body")
    {
        WalkScene walk;
        const Entity parent = walk.test.Create("Parent", {0.0f, 0.0f, 0.0f});
        BoxCollider wall;
        wall.center = {3.0f, 1.0f, 0.0f};
        wall.size = {1.0f, 2.0f, 4.0f};
        parent.Add(wall);
        parent.Add(MakeBody(true));
        const Entity player = walk.test.CreateChild(parent, "Player", {0.0f, 1.0f, 0.0f});
        player.Add(CharacterController{});
        // 自分の子の箱は通り、同じ体にある親の箱には当たる。
        static_cast<void>(add_box(walk, player, {1.2f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}));
        walk.test.Step();
        static_cast<void>(walk.MoveOnce(player, {5.0f, 0.0f, 0.0f}));
        CHECK(IsNear(walk.test.World(player).x, BLOCKED_X, 0.01f));
    }
}

TEST_CASE("character control: moving floors do not carry")
{
    for (const bool goes_up : {false, true})
    {
        CAPTURE(goes_up);
        WalkScene walk;
        const Entity floor = walk.AddStaticBox("Floor", {0.0f, -0.5f, 0.0f}, {20.0f, 1.0f, 20.0f});
        floor.Add(MakeBody(true));
        const Entity player = walk.AddCharacter("Player", {0.0f, 1.5f, 0.0f});
        walk.test.Step();
        Settle(walk, player);
        REQUIRE(walk.IsGrounded(player));
        const Vector3 start = walk.test.World(player);
        for (int frame = 0; frame < 25; ++frame)
        {
            // 1 m/s。
            const float distance = static_cast<float>(frame + 1) * PHYSICS_STEP_SECONDS;
            walk.RunOnce(PHYSICS_STEP_SECONDS, [&](SystemContext& context) {
                RigidbodyControl(context.scene, floor)
                    .MovePosition(goes_up ? Vector3{0.0f, -0.5f + distance, 0.0f} : Vector3{distance, -0.5f, 0.0f});
                static_cast<void>(CharacterControl(context.scene, player).Move({0.0f, -0.05f, 0.0f}));
            });
            if (goes_up)
            {
                // 足元は、床の面から 0 〜 Skin Width。床が通り抜けない。
                const float gap = walk.test.World(player).y - 1.0f - (walk.test.World(floor).y + 0.5f);
                CAPTURE(walk.test.World(player).y);
                CAPTURE(walk.test.World(floor).y);
                CHECK(gap > -0.01f);
                CHECK(gap < 0.08f + 0.01f);
            }
        }
        if (goes_up)
        {
            CHECK(walk.test.World(floor).y > -0.5f + 0.4f);
        }
        else
        {
            CHECK(walk.test.World(floor).x > 0.4f);
            CHECK(IsNear(walk.test.World(player).x, start.x, 0.001f));
            CHECK(IsNear(walk.test.World(player).z, start.z, 0.001f));
        }
    }
}

TEST_CASE("character control: a script dll can move a character")
{
    // DLL の登録は 1 回だけ。読んだあとに、登録済みのシステムから場面を作る。
    REQUIRE(LoadLibraryA("ScriptFixture.dll") != nullptr);
    PhysicsTestScene test;
    const Entity character = test.Create("FixtureCharacter", {0.0f, 5.0f, 0.0f});
    character.Add(CharacterController{});
    const Entity other = test.Create("Other", {0.0f, 5.0f, 10.0f});
    other.Add(CharacterController{});
    test.Step();
    CHECK(IsNear(test.World(character), {0.5f, 5.0f, 0.0f}, 0.001f));
    test.Step();
    CHECK(IsNear(test.World(character), {1.0f, 5.0f, 0.0f}, 0.001f));
    CHECK(IsSameBits(test.World(other), Vector3{0.0f, 5.0f, 10.0f}));
}
