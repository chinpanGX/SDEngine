#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "Core/Guid.h"
#include "Core/Reflection/ValueTypes.h"
#include "Physics/PhysicsContact.h"
#include "Physics/PhysicsShape.h"

namespace SDEngine::Scene
{
    class PhysicsScene;
    class Scene;

    enum class PhysicsEventType : uint8_t
    {
        Enter,
        Stay,
        Exit
    };

    struct ContactPoint
    {
        Vector3 point;
        // b から a への向き。
        Vector3 normal;
    };

    // Trigger でない形の組が、触れ始めた、触れている、離れた、の知らせ。1 つの組は 1 件。
    struct CollisionEvent
    {
        PhysicsEventType type = PhysicsEventType::Enter;
        // 体のエンティティ。a は b より GUID が小さい。
        Guid entity_a;
        Guid entity_b;
        // Collider のエンティティ。
        Guid collider_a;
        Guid collider_b;
        // Exit では空。並びの持ち主は PhysicsScene で、知らせの一覧と同じあいだ使える。
        std::span<const ContactPoint> contacts;
        // b の速度 - a の速度。刻みの始めの値。回る速さは入れない。
        Vector3 relative_velocity;
        // このフレームの何回目の刻みか。0 から。
        uint32_t step = 0;
    };

    // 片方か両方が Trigger の形の組の知らせ。触れ始めた刻みには、Enter と Stay の両方が出る。
    struct TriggerEvent
    {
        PhysicsEventType type = PhysicsEventType::Enter;
        Guid entity_a;
        Guid entity_b;
        Guid collider_a;
        Guid collider_b;
        uint32_t step = 0;
    };

    // FixedUpdate のシステムと、FixedUpdate を待ったタスクの続きでは、直前の 1 刻みの分を返す。
    // ほかの段階では、このフレームの刻みの分を全部返す。刻まないフレームでは空。
    // 世界が無ければ空。返した並びは、次の刻みかフレームまで使える。
    // 並びの順は、体の GUID（a、b）、Collider の GUID（a、b）、形の種類、step、種類（Exit、Enter、Stay）。
    // 消えたエンティティの GUID が入ることがある。Scene::FindEntity で確かめてから使う。
    [[nodiscard]] std::span<const CollisionEvent> GetCollisionEvents(Scene& scene);
    [[nodiscard]] std::span<const TriggerEvent> GetTriggerEvents(Scene& scene);

    // 触れた形の片側。PhysicsScene が、体と形の番号から引いて返す。
    struct ContactSide
    {
        Guid entity;
        Guid collider;
        Physics::ShapeType type = Physics::ShapeType::Box;
        // Character Controller の体か。同じエンティティの Capsule Collider と分ける。
        bool is_character = false;
        // 形を足したときと、切って戻したときに変わる番号。
        uint64_t shape_mark = 0;
        // Is Kinematic を変えたときに変わる番号。
        uint64_t motion_mark = 0;
        // 動き方が Dynamic か。6 つを固定した体も真。
        bool is_dynamic = false;
        // Dynamic で、固定していない軸が 1 つ以上あるか。
        bool is_free_dynamic = false;
        // 刻みの始めに、物理の計算が動かしていたか。
        bool was_active = false;
        // 刻みの始めの速度。
        Vector3 velocity;
    };

    // 前の刻みと比べて、知らせを作る。刻みの分とフレームの分を持つ。
    // 並びをメンバに持って使い回し、定常状態ではヒープを確保しない。
    class PhysicsEventLists
    {
      public:
        // フレームの分を空にする。
        void BeginFrame();
        // 真のあいだ、読む関数は刻みの分を返す。
        void SetInFixedUpdate(bool is_in_fixed_update);
        // contacts は、世界が最後の刻みで集めた組。
        void Step(const PhysicsScene& physics, std::span<const Physics::ContactInfo> contacts);
        // エンティティのどれかが引けなくなった組と知らせを消す。Exit は出さない。
        void RemoveDestroyed(Scene& scene);
        [[nodiscard]] std::span<const CollisionEvent> GetCollisionEvents() const;
        [[nodiscard]] std::span<const TriggerEvent> GetTriggerEvents() const;

      private:
        struct Side
        {
            Guid entity;
            Guid collider;
            Physics::ShapeType type = Physics::ShapeType::Box;
            uint64_t shape_mark = 0;
            uint64_t motion_mark = 0;
            bool is_character = false;
        };

        // 触れている組の鍵。a の entity は b より小さい。同じエンティティの組は、Character Controller の体が b。
        struct Pair
        {
            Side a;
            Side b;
            bool is_trigger = false;
        };

        // この刻みに触れていた組。
        struct Touch
        {
            Pair pair;
            uint32_t point_count = 0;
            std::array<Vector3, 4> points;
            Vector3 normal;
            float penetration_depth = 0.0f;
            Vector3 relative_velocity;
            // 世界の a が、組の b だったか。
            bool is_swapped = false;
        };

        struct Row
        {
            Pair pair;
            PhysicsEventType type = PhysicsEventType::Enter;
            uint32_t step = 0;
            // List の points の中の場所。
            uint32_t point_begin = 0;
            uint32_t point_count = 0;
            Vector3 relative_velocity;
        };

        struct List
        {
            std::vector<Row> rows;
            std::vector<ContactPoint> points;
            // rows から作り直す。
            std::vector<CollisionEvent> collisions;
            std::vector<TriggerEvent> triggers;
        };

        void CollectTouches(const PhysicsScene& physics, std::span<const Physics::ContactInfo> contacts);
        // 今の刻みに無い、前の刻みの組。
        void HandleGonePair(const PhysicsScene& physics, const Pair& pair);
        // faces は、同じ組の接触。全部の点を、接触ごとの法線で足す。
        void AddRow(const Pair& pair, PhysicsEventType type, const Vector3& relative_velocity,
                    std::span<const Touch> faces);
        static void Rebuild(List& list);

        List step_list;
        List frame_list;
        std::vector<Touch> touches;
        // 前の刻みに触れていた組。鍵の順。
        std::vector<Pair> previous;
        std::vector<Pair> next;
        // このフレームで、次の刻みが何回目か。
        uint32_t step_index = 0;
        bool is_in_fixed_update = false;
    };
}
