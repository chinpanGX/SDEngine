#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

#include "Core/Guid.h"
#include "Physics/CharacterMover.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/Physics/CapsuleCollider.h"
#include "Scene/Physics/CharacterControl.h"
#include "Scene/Physics/PhysicsEvents.h"
#include "Scene/Physics/PhysicsHierarchy.h"

namespace SDEngine::Scene
{
    class PhysicsScene;
    class Scene;

    // Character Controller ごとの体、動かす物、最後の Move の結果、SimpleMove の 2 つの速さ。PhysicsScene が 1 つ持つ。
    // 体は、キャラクターだけの Kinematic のカプセル。同じエンティティの Rigidbody や Collider の体とは別にする。
    // 無効、非アクティブ、使えない値の部品は「使わない部品」。刻みでは体を消し、検索の前には体を残して外すだけにする。
    // どちらでも、行（床に触れた印と 2 つの速さ）は残す。
    // 並びと表をメンバに持って使い回し、定常状態ではヒープを確保しない。世界より先に捨てる。
    class CharacterScene
    {
      public:
        // next_mark は、触れている組の鍵に使う番号の、次の値。PhysicsScene と同じ並びから取る。
        CharacterScene(Physics::PhysicsWorld& world, uint64_t& next_mark);

        // 階層を回る前に呼ぶ。
        void BeginCollect();
        // nodes[index] の部品を調べる。使える部品は、階層の順の並びに入れる。使えない値なら、その理由を返す。
        [[nodiscard]] PhysicsProblem Collect(std::span<const PhysicsNode> nodes, uint32_t index, uint32_t layer);
        // 刻みの「消す」。使わない部品の体と、消えた部品とエンティティの行を消す。
        void RemoveUnused();
        // 検索の前の「消す」の代わり。体は残し、使わない部品の行に印を付ける。
        void MarkUnused();
        // 「変える」。is_query が真なら、形とレイヤーだけ。偽なら、中心と姿勢と、切って戻した印も合わせる。
        // step_end_revision は、前の刻みの終わりの、TrackedBool の通し番号。
        void UpdateBodies(bool is_query, uint64_t step_end_revision);
        // 「足す」。体の数の上限に当たったら、残りは足さず、次に呼ばれたときに階層の順でまた足す。
        void AddBodies();
        // scene から GUID で引けなくなったエンティティの行を、体ごと消す。
        void RemoveDestroyed(Scene& scene);

        // body がキャラクターの体で、今使える部品なら、そのエンティティ。
        [[nodiscard]] std::optional<Guid> FindUsableEntity(Physics::BodyId body) const;
        [[nodiscard]] std::optional<ContactSide> FindContactSide(Physics::BodyId body) const;
        [[nodiscard]] std::optional<ContactSide> FindContactSide(const Guid& entity) const;

        // 下の 4 つは、CharacterControl だけが使う。entity は、Character Controller を持つこと。
        CollisionSides Move(Scene& scene, PhysicsScene& physics, const Entity& entity, const Vector3& motion);
        bool SimpleMove(Scene& scene, PhysicsScene& physics, const Entity& entity, const Vector3& speed);
        [[nodiscard]] bool IsGrounded(const Guid& entity) const;
        [[nodiscard]] std::span<const CharacterHit> GetHits(Scene& scene, const Entity& entity) const;

      private:
        // 当たった相手を覚える数の上限。
        static constexpr size_t HIT_COUNT = 256;

        // この合わせで使う部品。
        struct Entry
        {
            Guid guid;
            Entity entity;
            Physics::CharacterDesc desc;
            // 世界に入れる体の形。
            Physics::ShapeDesc shape;
            // Transform から求めた、カプセルの中心（ワールド）。
            Vector3 center;
            // enabled と、エンティティと祖先の is_active が、最後に変わったときの番号。
            uint64_t revision = 0;
        };

        struct Row
        {
            // 行を作るときに入れる。Entity は、既定の値で作れない。
            std::optional<Entity> entity;
            // 体が無いあいだは無効。
            Physics::BodyId body;
            std::unique_ptr<Physics::CharacterMover> mover;
            Physics::ShapeDesc shape;
            // カプセルの中心（ワールド）。Move は、Transform を読まずに、ここから動く。
            Vector3 center;
            // 世界の体の位置。違うときだけ体を移す。動かない刻みに、周りの眠った体を起こさないため。
            Vector3 body_center;
            // 偽なら、検索、知らせ、ほかのキャラクターの当たりから外す。
            bool is_usable = false;
            bool is_grounded = false;
            // SimpleMove の縦の速さと、最後に使った横の速さ（x と z）。
            float vertical_speed = 0.0f;
            Vector3 horizontal_speed;
            std::vector<CharacterHit> hits;
            uint64_t shape_mark = 0;
            // shape_mark を付けたときの、TrackedBool の通し番号。これより新しい revision は、切って戻した印。
            uint64_t marked_revision = 0;
            // 最後に、使う部品として集めた回。
            uint64_t pass = 0;
        };

        struct SidedHit
        {
            CharacterHit hit;
            Physics::CharacterContactSide side = Physics::CharacterContactSide::Sides;
        };

        enum class MoveTarget : uint8_t
        {
            // 無効か非アクティブ。前の結果を残す。
            Paused,
            // 使えない部品か、体が無い。
            Blocked,
            Ready
        };

        [[nodiscard]] MoveTarget FindMoveTarget(Scene& scene, const Entity& entity, Row*& row);
        // row を motion だけ動かし、Transform と結果を書く。
        CollisionSides MoveRow(Scene& scene, PhysicsScene& physics, const Entity& entity, Row& row,
                               const Vector3& motion);
        void MarkShape(Row& row);
        void RemoveBody(Row& row);
        static void ClearResult(Row& row);

        Physics::PhysicsWorld& world;
        uint64_t& next_mark;
        // 階層の順。
        std::vector<Entry> entries;
        std::unordered_map<Guid, Row, GuidHash> rows;
        // 体の番号（BodyId の value）から、エンティティを引く。
        std::unordered_map<uint32_t, Guid> body_entities;
        // 大きさを求めるときに値を写す、Y 向きのカプセル。拡大の決まりを Capsule Collider と 1 つにするため。
        CapsuleCollider capsule;
        std::vector<Physics::IgnoredShape> ignored_shapes;
        std::vector<Physics::OtherCharacter> others;
        // 並べる前の、当たった相手。
        std::vector<SidedHit> sided_hits;
        // 体の数の上限に当たったので、この合わせでは、もう足さない。
        bool is_limit_reached = false;
        uint64_t pass = 0;
    };
}
