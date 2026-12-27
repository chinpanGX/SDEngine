#pragma once

#include <cstdint>
#include <memory>
#include <span>

#include "Core/Math.h"
#include "Core/Reflection/ValueTypes.h"
#include "Core/Result.h"
#include "Physics/PhysicsBody.h"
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
        // 速度は残す。
        void SetBodyPose(BodyId body, const BodyPose& pose);
        [[nodiscard]] BodyVelocity GetBodyVelocity(BodyId body) const;
        // 0 でない速度は、眠った体を起こす。動かない体では、何もしない。
        void SetBodyVelocity(BodyId body, const BodyVelocity& velocity);
        // ワールドの値。
        [[nodiscard]] Vector3 GetBodyCenterOfMass(BodyId body) const;
        // ワールドの値。
        [[nodiscard]] Bounds GetBodyBounds(BodyId body) const;
        [[nodiscard]] bool IsBodySleeping(BodyId body) const;
        [[nodiscard]] uint32_t GetBodyCount() const;

        void SetGravity(const Vector3& gravity);
        // matrix[a] の b ビット目か、matrix[b] の a ビット目が 0 なら、レイヤー a と b は当たらない。
        // 作った直後は全部が当たる。要素は 32 個。
        void SetLayerCollisionMatrix(std::span<const uint32_t> matrix);
        // delta_seconds は 0 より大きい値。ヒープを確保しない。
        void Step(float delta_seconds);

      private:
        class Impl;
        std::unique_ptr<Impl> impl;
    };
}
