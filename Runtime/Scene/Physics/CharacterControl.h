#pragma once

#include <span>

#include "Core/Guid.h"
#include "Core/Reflection/ValueTypes.h"
#include "Scene/Entity.h"

namespace SDEngine::Scene
{
    class Scene;

    // Move で当たった所。法線の向きではなく、どの向きの動きで当たったか。
    struct CollisionSides
    {
        bool sides = false;
        bool above = false;
        bool below = false;
    };

    struct CharacterHit
    {
        // 体のエンティティ。
        Guid entity;
        Guid collider;
        Vector3 point;
        // 相手からキャラクターへの向き。
        Vector3 normal;
    };

    // Character Controller を 1 つ動かす入口。値を持たないので、その場で作って使う。覚えておかない。
    // メインスレッドで、システムの Update から呼ぶ。値はワールドの座標。
    // 再生中でない、部品が無い、無効、非アクティブなら、何もせず、偽と空を返す。
    // 無効と非アクティブでは、IsGrounded だけは前の値を返す。
    // 数でない値、使えない部品、体の数の上限で体が無いあいだも、動かさずに偽と空を返す。
    class CharacterControl
    {
      public:
        CharacterControl(Scene& target_scene, Entity target_entity);
        // motion はメートル。重力は掛けない。Rigidbody は押さない。Trigger と、レイヤーの組が切の相手は通す。
        // 部品の min_move_distance より短い動きは、動かさない。
        // 前の刻みの位置から動く。Transform
        // を書いたのと同じフレームで呼ぶと、書いた位置は消える（親を動かしたときも同じ）。 瞬間移動は、Transform
        // を書いたあと、物理が 1 回刻むまで Move と SimpleMove を呼ばない。 物理の検索と Trigger
        // には、次の刻みから新しい位置で当たる。
        CollisionSides Move(const Vector3& motion);
        // speed は m/s。y は使わない。重力を掛ける。戻り値は床に触れたか。
        // x か z が数でないか無限大なら、動かず、偽を返す。
        // 前の呼び出しで床に触れていなければ、speed は使わず、最後に使った横の速さで動く。
        bool SimpleMove(const Vector3& speed);
        // 最後の Move か SimpleMove の、下への動きが床で止まったか。横だけの Move のあとは偽。
        [[nodiscard]] bool IsGrounded() const;
        // 最後の Move か SimpleMove で当たった相手。Collider と当たった所の組ごとに 1 件。
        // 次の Move か SimpleMove まで使える。
        [[nodiscard]] std::span<const CharacterHit> GetHits() const;

      private:
        Scene& scene;
        Entity entity;
    };
}
