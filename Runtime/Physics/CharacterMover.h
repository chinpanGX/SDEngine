#pragma once

#include <cstdint>
#include <memory>
#include <span>

#include "Core/Reflection/ValueTypes.h"
#include "Physics/PhysicsBody.h"

namespace SDEngine::Physics
{
    class PhysicsWorld;

    // 長さはメートル、角度は度。どれも使える値だけを渡す。
    struct CharacterDesc
    {
        float radius = 0.5f;
        // 両端の半球を除いた長さの半分。0 でもよい。
        float half_height = 0.5f;
        float slope_limit = 45.0f;
        float step_offset = 0.3f;
        float skin_width = 0.08f;
        // 0〜31。レイヤーの組が切の相手は通す。
        uint32_t layer = 0;
    };

    // どの向きの動きで当たったか。法線の向きではない。
    enum class CharacterContactSide : uint8_t
    {
        Sides,
        Above,
        Below
    };

    struct CharacterContact
    {
        // ほかのキャラクターに当たったときも、その体。
        BodyId body;
        CharacterContactSide side = CharacterContactSide::Sides;
        uint32_t shape_index = 0;
        Vector3 point;
        // 相手からキャラクターへの向き。
        Vector3 normal;
    };

    class CharacterMover;

    // mover は、先に SetDesc を呼んでおく。body は、当たったときに CharacterContact::body で返す。
    struct OtherCharacter
    {
        const CharacterMover* mover = nullptr;
        BodyId body;
        // 今のカプセルの中心。
        Vector3 position;
    };

    // 当てない形。体は、レイヤーや持ち主の違う形を 1 つにまとめるので、形ごとに指す。
    struct IgnoredShape
    {
        BodyId body;
        uint32_t shape_index = 0;
    };

    // ワールドの Y に立つカプセルを、当たりを調べながら動かす。世界より先に捨てる。Jolt の型は .cpp に隠す。
    // コピーも移動もしない。世界を作ったスレッドだけで使う。
    class CharacterMover
    {
      public:
        explicit CharacterMover(PhysicsWorld& world);
        ~CharacterMover();

        CharacterMover(const CharacterMover&) = delete;
        CharacterMover& operator=(const CharacterMover&) = delete;

        // 前と同じ値なら、何も作り直さない。
        void SetDesc(const CharacterDesc& desc);
        // position はカプセルの中心。戻り値は動いたあとの中心。
        // ignored_shapes、Trigger の形、レイヤーの組が切の形とキャラクターは通す。
        // others には、OtherCharacter::position の位置で当たる。自分は入れない。
        // 当たった相手は、256 件まで覚える。慣らしたあとは、ヒープを確保しない。
        [[nodiscard]] Vector3 Move(const Vector3& position, const Vector3& displacement,
                                   std::span<const IgnoredShape> ignored_shapes,
                                   std::span<const OtherCharacter> others);
        // 最後の Move で当たった相手。次の Move まで使える。
        [[nodiscard]] std::span<const CharacterContact> GetContacts() const;

      private:
        class Impl;
        std::unique_ptr<Impl> impl;
    };
}
