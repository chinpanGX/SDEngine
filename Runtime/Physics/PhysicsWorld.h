#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "Core/Math.h"
#include "Core/Reflection/ValueTypes.h"
#include "Core/Result.h"
#include "Physics/PhysicsBody.h"
#include "Physics/PhysicsContact.h"
#include "Physics/PhysicsQuery.h"
#include "Physics/PhysicsShape.h"

namespace SDEngine::Physics
{
    // 体と接触の数の上限は、世界を作るときに確保する。あとから増やせない。
    struct PhysicsWorldDesc
    {
        uint32_t max_bodies = 10240;
        uint32_t max_body_pairs = 65536;
        uint32_t max_contacts = 20480;
        // 1 刻みの計算が使う一時メモリ。足りない分は、ヒープから取る。
        uint32_t temp_memory_bytes = 32u * 1024u * 1024u;
        Vector3 gravity{0.0f, -9.81f, 0.0f};
    };

    enum class PhysicsError : uint8_t
    {
        BodyLimitExceeded,
        InvalidShape
    };

    // 物理の世界 1 つ。単位はメートル、秒、キログラム、ラジアン。
    // コピーも移動もしない。作ったスレッドだけで使う。計算も、Step を呼んだスレッドだけで行う。
    // 無効な BodyId、有限でない値、0 以下の質量、負の減衰は、呼ぶ側のバグとして Check で止める。
    // 形の表面の値（負か有限でない摩擦、0〜1 の外の bounciness、0〜3 の外の混ぜ方）も同じ。
    class PhysicsWorld
    {
      public:
        explicit PhysicsWorld(const PhysicsWorldDesc& desc);
        ~PhysicsWorld();

        PhysicsWorld(const PhysicsWorld&) = delete;
        PhysicsWorld& operator=(const PhysicsWorld&) = delete;

        // shapes が空の体は、当たらずに動く。
        // 形の長さが 0 以下か有限でないとき、形の position か rotation が有限でないときは、InvalidShape
        // を返し、体を足さない。 体が上限に達しているときは、BodyLimitExceeded を返す。
        [[nodiscard]] Result<BodyId, PhysicsError> AddBody(const BodyDesc& desc, std::span<const ShapeDesc> shapes);
        // 周りの眠った体を起こす。
        void RemoveBody(BodyId body);
        // pose のほかの値を変える。形は作り直さない。前と違う値が 1 つでもあれば、その体を起こす。
        void SetBodyProperties(BodyId body, const BodyDesc& desc);
        // 失敗したときは、前の形、姿勢、速度、眠りをそのまま残す。
        [[nodiscard]] Result<void, PhysicsError> SetBodyShapes(BodyId body, std::span<const ShapeDesc> shapes);
        // surfaces は、体を作ったときの形の並びと同じ数と順。数が違えば Check で止める。形と速度は変えない。
        // 体と、体に触れている体を起こす。眠った体も次の刻みから新しい値を使うため。
        // 全部の値が今と同じなら、何もしない。
        void SetBodySurfaces(BodyId body, std::span<const SurfaceMaterial> surfaces);

        [[nodiscard]] BodyPose GetBodyPose(BodyId body) const;
        // 速度と、ためた力は残す。MoveKinematicBody の行き先は捨てる。
        void SetBodyPose(BodyId body, const BodyPose& pose);
        [[nodiscard]] BodyVelocity GetBodyVelocity(BodyId body) const;
        // 0 でない速度は、眠った体を起こす。動かない体では、何もしない。
        void SetBodyVelocity(BodyId body, const BodyVelocity& velocity);
        // 次の Step で使う力をためて、体を起こす。全部が 0 なら起こさない。動き方が Dynamic でない体では、何もしない。
        void AddBodyForces(BodyId body, const BodyForces& forces);
        // 次の Step で着くように、速度を持って動かす。空のほうは、前に頼んだ値か、今の姿勢のまま。
        // 固定した位置の軸は動かない。固定した回転の軸は、回転は止めず、Step のあとに読む回る速さだけを 0 にする。
        // 動き方が Kinematic でない体は、Check で止める。
        void MoveKinematicBody(BodyId body, const std::optional<Vector3>& position,
                               const std::optional<Quaternion>& rotation);
        // 速度と、ためた力を捨てて眠らせる。動き方が Dynamic でない体では、何もしない。
        void SleepBody(BodyId body);
        // 動き方が Dynamic でない体では、何もしない。
        void WakeBody(BodyId body);
        // ワールドの値。
        [[nodiscard]] Vector3 GetBodyCenterOfMass(BodyId body) const;
        // ワールドの値。
        [[nodiscard]] Bounds GetBodyBounds(BodyId body) const;
        // Kinematic の体は、動かしたあとの 2 刻みまでを除いて、眠っているとみなす。
        // 位置と回転を全部固定した Dynamic の体は、SleepBody を呼ぶまで眠らない。
        [[nodiscard]] bool IsBodySleeping(BodyId body) const;
        // 物理の計算が、この体を動かしているか。動かない体と、6 つを固定した Dynamic の体では、いつも偽。
        [[nodiscard]] bool IsBodyActive(BodyId body) const;
        [[nodiscard]] uint32_t GetBodyCount() const;
        // 最後の Step で触れていた組。次の Step まで使える。順は決まっていない。同じ組が 2 回入ることがある。
        // 位置は、Step の始めのもの。
        [[nodiscard]] std::span<const ContactInfo> GetContacts() const;

        // 検索の 3 つは、見つけたものを hits の後ろに足す。並べない。ヒープを確保するのは、hits が伸びるときだけ。
        // 始点を含む形と、始めから重なる形は足さない。使えない値は、呼ぶ側のバグとして Check で止める。
        // direction は長さ 1。max_distance は 0 より大きい値で、無限大でもよい。
        void CastRay(const Vector3& origin, const Vector3& direction, float max_distance, const QueryFilter& filter,
                     std::vector<QueryHit>& hits) const;
        // shape の position と rotation は、始めのワールドの姿勢。layer、surface、is_trigger は使わない。
        void CastShape(const ShapeDesc& shape, const Vector3& direction, float max_distance, const QueryFilter& filter,
                       std::vector<QueryHit>& hits) const;
        void OverlapShape(const ShapeDesc& shape, const QueryFilter& filter, std::vector<OverlapHit>& hits) const;
        // body を direction（長さ 1）へ動かしたときに、Static か Kinematic の体の、動きに逆らう面に当たるまでの
        // 長さを返す。当たらなければ max_distance を返す。始めから重なっていて、動きに逆らう相手があれば 0 を返す。
        // Trigger と、レイヤーが当たらない形は見ない。Dynamic の体も見ない。体は動かさない。ヒープを確保しない。
        [[nodiscard]] float GetFreeDistance(BodyId body, const Vector3& direction, float max_distance) const;

        void SetGravity(const Vector3& gravity);
        // matrix[a] の b ビット目か、matrix[b] の a ビット目が 0 なら、レイヤー a と b は当たらない。
        // 作った直後は全部が当たる。要素は 32 個。
        void SetLayerCollisionMatrix(std::span<const uint32_t> matrix);
        // delta_seconds は 0 より大きい値。ヒープを確保しない。
        void Step(float delta_seconds);

      private:
        // キャラクターを動かす計算が、同じ Jolt の世界を読むため。
        friend class CharacterMover;
        class Impl;
        std::unique_ptr<Impl> impl;
    };
}
