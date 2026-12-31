#include "pch.h"

#include "Physics/CharacterMover.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

#include "Core/Assert.h"

#pragma warning(push, 0)
#include <Jolt/Jolt.h>

#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/Body.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Body/BodyLockInterface.h>
#include <Jolt/Physics/Character/CharacterVirtual.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayer.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/ObjectLayer.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/Shape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/ShapeFilter.h>
#include <Jolt/Physics/Collision/SimShapeFilter.h>
#include <Jolt/Physics/EPhysicsUpdateError.h>
#include <Jolt/Physics/PhysicsSystem.h>
#pragma warning(pop)

#include "Physics/PhysicsWorldImpl.h"
#include "Physics/QueryLeafFilter.h"

namespace SDEngine::Physics
{
    namespace
    {
        // 覚える接触の上限。Jolt が 1 回の動きで集める数の上限と同じ。
        constexpr size_t MAX_CONTACTS = 256;
        // 1 つの向きの動きで、重なりを見逃す Dynamic の体の形の上限。超えた分は、ふつうの当たりとして扱う。
        constexpr size_t MAX_PASSED_SHAPES = 16;
        // これ以下の half_height は球にする。検索の形と同じ決まり。
        constexpr float MIN_CAPSULE_HALF_HEIGHT = 1.0e-5f;
        // Jolt の既定の 0.001 では、0.001 以下の下の動きで床を見つけず、床へ少しずつ沈む。
        constexpr float COLLISION_TOLERANCE = 1.0e-5f;
        // Jolt は、0 度に近い上限では坂の判定をやめる。90 度では、壁も上れる面になる。
        constexpr float MIN_SLOPE_DEGREES = 1.0f;
        constexpr float MAX_SLOPE_DEGREES = 89.0f;
        // 進む向きと法線の内積が、これより小さい接触を「逆らう」とする。床の法線の丸めの誤差を外すため。
        constexpr float OPPOSING_DOT = -0.01f;
        // 足元が床に触れているとみなす、接触までの距離と、法線の y の下限。
        constexpr float FLOOR_CONTACT_DISTANCE = 0.01f;
        constexpr float FLOOR_NORMAL_Y = 0.01f;
        // 横に進めなかった分が、これより大きいときだけ段を調べる。
        constexpr float MIN_BLOCKED_DISTANCE = 1.0e-4f;
        // 段の上へ進む長さの下限と、段の奥に床があるかを調べる長さに足す余裕。
        constexpr float STEP_FORWARD_MARGIN = 0.02f;

        [[nodiscard]] bool IsSameShape(const CharacterDesc& a, const CharacterDesc& b)
        {
            return a.radius == b.radius && a.half_height == b.half_height && a.skin_width == b.skin_width;
        }

        [[nodiscard]] float GetSlopeRadians(const CharacterDesc& desc)
        {
            return std::clamp(desc.slope_limit, MIN_SLOPE_DEGREES, MAX_SLOPE_DEGREES) * std::numbers::pi_v<float> /
                   180.0f;
        }

        [[nodiscard]] bool IsOpposing(const JPH::CharacterContact& contact, JPH::Vec3Arg direction)
        {
            return contact.mHadCollision && !contact.mWasDiscarded &&
                   direction.Dot(contact.mContactNormal) < OPPOSING_DOT;
        }
    }

    class CharacterMover::Impl final : public JPH::CharacterContactListener
    {
      public:
        explicit Impl(PhysicsWorld::Impl& world) : world(world)
        {
            this->contacts.reserve(MAX_CONTACTS);
            this->horizontal_contacts.reserve(MAX_CONTACTS);
            this->passed_shapes.reserve(MAX_PASSED_SHAPES);
            this->other_characters.mCharacters.reserve(MAX_CONTACTS);
        }

        // 相手の速度をもらわない。動く床に運ばれないようにするため。
        void OnAdjustBodyVelocity(const JPH::CharacterVirtual*, const JPH::Body&, JPH::Vec3& linear_velocity,
                                  JPH::Vec3& angular_velocity) override
        {
            linear_velocity = JPH::Vec3::sZero();
            angular_velocity = JPH::Vec3::sZero();
        }

        // 相手を押さない。mCanPushCharacter は、Dynamic の体だけ偽にする。偽の体は、キャラクターを止めるが、
        // 押し返さない。重なった Dynamic の体は、刻みで体のほうが押し出される。ほかは真のままにする。
        // 偽だと、めり込みを直せない。
        void OnContactAdded(const JPH::CharacterVirtual*, const JPH::CharacterContact& contact,
                            JPH::CharacterContactSettings& settings) override
        {
            settings.mCanReceiveImpulses = false;
            settings.mCanPushCharacter = contact.mMotionTypeB != JPH::EMotionType::Dynamic;
            this->NotePassedShape(contact);
        }

        void OnContactPersisted(const JPH::CharacterVirtual*, const JPH::CharacterContact& contact,
                                JPH::CharacterContactSettings& settings) override
        {
            settings.mCanReceiveImpulses = false;
            settings.mCanPushCharacter = contact.mMotionTypeB != JPH::EMotionType::Dynamic;
            this->NotePassedShape(contact);
        }

        void OnCharacterContactAdded(const JPH::CharacterVirtual*, const JPH::CharacterContact&,
                                     JPH::CharacterContactSettings& settings) override
        {
            settings.mCanReceiveImpulses = false;
        }

        void OnCharacterContactPersisted(const JPH::CharacterVirtual*, const JPH::CharacterContact&,
                                         JPH::CharacterContactSettings& settings) override
        {
            settings.mCanReceiveImpulses = false;
        }

        // Dynamic の体は、近づく動きだけを止める。Skin Width の中まで来ていて、今の動きに逆らわない Dynamic の
        // 体の形を覚える。Move は、覚えた形を外して動きをやり直す。外さないと、押し返さない体のめり込みが残り、
        // 離れる動きと沿う動きまで止まるか、直交する向きへずれる。
        // 動きに逆らう形は外さない。外すと、止まった箱へ歩いたときに通り抜けて、箱を押し続ける。Dynamic の体は
        // キャラクターより小さい体に当たって止まるので、その面はいつもキャラクターの形の内側にある。
        // 体ごとではなく、形ごとに外す。床と壁を 1 つの体に持つ台車で、足元の床が逆らわない横の動きのときに、
        // 壁まで通り抜けないため。
        void NotePassedShape(const JPH::CharacterContact& contact)
        {
            // Jolt の距離は、Skin Width の分だけ引いてある。
            const bool is_overlapping = contact.mDistance < 0.0f;
            const bool is_opposing = this->move_direction.Dot(contact.mContactNormal) < OPPOSING_DOT;
            if (contact.mMotionTypeB != JPH::EMotionType::Dynamic || contact.mIsSensorB || !is_overlapping ||
                is_opposing || this->passed_shapes.size() >= MAX_PASSED_SHAPES)
            {
                return;
            }
            const JPH::Body* const body =
                this->world.physics_system->GetBodyLockInterfaceNoLock().TryGetBody(contact.mBodyB);
            if (body == nullptr)
            {
                return;
            }
            const IgnoredShape shape{BodyId{contact.mBodyB.GetIndexAndSequenceNumber()},
                                     GetShapeIndex(this->world.shape_data, *body, contact.mSubShapeIDB)};
            const auto is_same = [&shape](const IgnoredShape& passed) {
                return passed.body.value == shape.body.value && passed.shape_index == shape.shape_index;
            };
            if (!std::ranges::any_of(this->passed_shapes, is_same))
            {
                this->passed_shapes.push_back(shape);
            }
        }

        void Create()
        {
            const JPH::RefConst<JPH::Shape> shape =
                this->desc.half_height <= MIN_CAPSULE_HALF_HEIGHT
                    ? JPH::RefConst<JPH::Shape>(new JPH::SphereShape(this->desc.radius))
                    : JPH::RefConst<JPH::Shape>(new JPH::CapsuleShape(this->desc.half_height, this->desc.radius));
            const JPH::Ref<JPH::CharacterVirtualSettings> settings = new JPH::CharacterVirtualSettings();
            settings->mShape = shape;
            settings->mMaxSlopeAngle = GetSlopeRadians(this->desc);
            // 相手を押さない。
            settings->mMass = 0.0f;
            settings->mMaxStrength = 0.0f;
            settings->mCollisionTolerance = COLLISION_TOLERANCE;
            // Jolt は、当たりを調べる形を mCharacterPadding だけ上げる。打ち消して、位置をカプセルの中心にする。
            settings->mCharacterPadding = this->desc.skin_width;
            settings->mShapeOffset = JPH::Vec3(0.0f, -this->desc.skin_width, 0.0f);
            JPH::PhysicsSystem* const system = this->world.physics_system.get();
            this->character =
                new JPH::CharacterVirtual(settings, JPH::RVec3::sZero(), JPH::Quat::sIdentity(), 0, system);
            this->character->SetListener(this);
            this->character->SetCharacterVsCharacterCollision(&this->other_characters);
            // ほかのキャラクターが当たる、代わりの物。Jolt は自分と相手の mCharacterPadding を両方足すので、
            // 相手の分を 0 にして、間を動く側の Skin Width だけにする。
            settings->mCharacterPadding = 0.0f;
            settings->mShapeOffset = JPH::Vec3::sZero();
            this->stand_in =
                new JPH::CharacterVirtual(settings, JPH::RVec3::sZero(), JPH::Quat::sIdentity(), 0, system);
        }

        // 今の接触のうち、direction の動きに逆らったものを、output に足す。
        template <typename GetSide>
        void Collect(JPH::Vec3Arg direction, std::vector<CharacterContact>& output, const GetSide& get_side) const
        {
            const JPH::BodyLockInterface& bodies = this->world.physics_system->GetBodyLockInterfaceNoLock();
            for (const JPH::CharacterContact& contact : this->character->GetActiveContacts())
            {
                if (!IsOpposing(contact, direction) || output.size() >= MAX_CONTACTS)
                {
                    continue;
                }
                CharacterContact result;
                if (contact.mCharacterB != nullptr)
                {
                    result.body = BodyId{static_cast<uint32_t>(contact.mUserData)};
                }
                else
                {
                    const JPH::Body* const body = bodies.TryGetBody(contact.mBodyB);
                    if (body == nullptr)
                    {
                        continue;
                    }
                    result.body = BodyId{contact.mBodyB.GetIndexAndSequenceNumber()};
                    result.shape_index = GetShapeIndex(this->world.shape_data, *body, contact.mSubShapeIDB);
                }
                result.side = get_side(contact);
                result.point = FromJolt(JPH::Vec3(contact.mPosition));
                result.normal = FromJolt(contact.mContactNormal);
                output.push_back(result);
            }
        }

        [[nodiscard]] bool IsOnFloor() const
        {
            for (const JPH::CharacterContact& contact : this->character->GetActiveContacts())
            {
                if (!contact.mWasDiscarded && contact.mDistance <= FLOOR_CONTACT_DISTANCE &&
                    contact.mContactNormal.GetY() >= FLOOR_NORMAL_Y)
                {
                    return true;
                }
            }
            return false;
        }

        // 段として上る相手の、水平の法線（長さ 1）。無ければ偽。
        // 高さを見るのは、カプセルの底が丸いため。上げた位置から縁を滑って、Step Offset より高い段も上る。
        [[nodiscard]] bool FindStepNormal(JPH::Vec3Arg direction, JPH::Vec3& normal) const
        {
            // 足元は、カプセルの下端から Skin Width だけ下。そこから Step Offset + Skin Width まで上れる。
            const float top = this->character->GetPosition().GetY() - this->desc.half_height - this->desc.radius +
                              this->desc.step_offset;
            float lowest_dot = 0.0f;
            bool is_found = false;
            for (const JPH::CharacterContact& contact : this->character->GetActiveContacts())
            {
                if (!IsOpposing(contact, direction) || !this->character->IsSlopeTooSteep(contact.mSurfaceNormal) ||
                    contact.mPosition.GetY() > top)
                {
                    continue;
                }
                const JPH::Vec3 horizontal(contact.mContactNormal.GetX(), 0.0f, contact.mContactNormal.GetZ());
                const float dot = direction.Dot(contact.mContactNormal);
                if (horizontal.LengthSq() > 1.0e-12f && (!is_found || dot < lowest_dot))
                {
                    lowest_dot = dot;
                    normal = horizontal.Normalized();
                    is_found = true;
                }
            }
            return is_found;
        }

        PhysicsWorld::Impl& world;
        CharacterDesc desc;
        // character の Jolt の設定より先に置く。character が、壊れるまでこれを指すため。
        JPH::CharacterVsCharacterCollisionSimple other_characters;
        JPH::Ref<JPH::CharacterVirtual> character;
        JPH::Ref<JPH::CharacterVirtual> stand_in;
        std::vector<CharacterContact> contacts;
        // 横の動きの接触。段を上ったら捨てるので、分けて持つ。
        std::vector<CharacterContact> horizontal_contacts;
        // 今の向きの動きのあいだ、当たりから外す Dynamic の体の形。
        std::vector<IgnoredShape> passed_shapes;
        // 今の動きの向き（長さ 1）。
        JPH::Vec3 move_direction = JPH::Vec3::sZero();
    };

    CharacterMover::CharacterMover(PhysicsWorld& world) : impl(std::make_unique<Impl>(*world.impl))
    {
    }

    CharacterMover::~CharacterMover() = default;

    void CharacterMover::SetDesc(const CharacterDesc& desc)
    {
        Impl& self = *this->impl;
        Check(desc.layer < LAYER_COUNT, "the character layer is out of range");
        const bool needs_create = self.character == nullptr || !IsSameShape(self.desc, desc);
        self.desc = desc;
        if (needs_create)
        {
            // mCharacterPadding は、作ったあとは変えられない。
            self.Create();
        }
        else
        {
            self.character->SetMaxSlopeAngle(GetSlopeRadians(desc));
        }
    }

    Vector3 CharacterMover::Move(const Vector3& position, const Vector3& displacement,
                                 std::span<const IgnoredShape> ignored_shapes, std::span<const OtherCharacter> others)
    {
        Impl& self = *this->impl;
        Check(self.character != nullptr, "SetDesc must be called before Move");
        self.contacts.clear();
        self.horizontal_contacts.clear();
        self.passed_shapes.clear();

        QueryFilter query_filter;
        query_filter.hits_triggers = false;
        query_filter.layer_mask = 0;
        for (uint32_t layer = 0; layer < LAYER_COUNT; ++layer)
        {
            if (LayersCollide(self.world.matrix, self.desc.layer, layer))
            {
                query_filter.layer_mask |= 1u << layer;
            }
        }
        const JPH::PhysicsSystem& system = *self.world.physics_system;
        const LeafFilter shape_filter(system, self.world.shape_data, query_filter, ignored_shapes, &self.passed_shapes);
        const JPH::BroadPhaseLayerFilter broad_phase_filter;
        const JPH::ObjectLayerFilter object_filter;
        const JPH::BodyFilter body_filter;
        JPH::TempAllocator& allocator = *self.world.temp_allocator;

        self.other_characters.mCharacters.clear();
        for (const OtherCharacter& other : others)
        {
            const Impl& other_impl = *other.mover->impl;
            if (other.mover == this || other_impl.stand_in == nullptr ||
                !LayersCollide(self.world.matrix, self.desc.layer, other_impl.desc.layer) ||
                self.other_characters.mCharacters.size() >= MAX_CONTACTS)
            {
                continue;
            }
            // 速度は 0 のままにする。Jolt は、相手の速度で自分を押すため。
            other_impl.stand_in->SetPosition(ToJolt(other.position));
            other_impl.stand_in->SetUserData(other.body.value);
            self.other_characters.mCharacters.push_back(other_impl.stand_in.GetPtr());
        }

        JPH::CharacterVirtual& character = *self.character;
        character.SetPosition(ToJolt(position));
        // 動かす量を、時間 1 の速度として渡す。動きのたびに 0 に戻し、次の動きへ持ち越さない。
        const auto update = [&](JPH::Vec3Arg velocity) {
            const JPH::RVec3 start = character.GetPosition();
            // 重なっていた Dynamic の体の形が見つかったら、その形を外してやり直す。覚える数に上限があるので、終わる。
            size_t passed_count = 0;
            do
            {
                passed_count = self.passed_shapes.size();
                character.SetPosition(start);
                character.SetLinearVelocity(velocity);
                character.Update(1.0f, JPH::Vec3::sZero(), broad_phase_filter, object_filter, body_filter, shape_filter,
                                 allocator);
                character.SetLinearVelocity(JPH::Vec3::sZero());
            } while (self.passed_shapes.size() != passed_count);
        };
        const JPH::Vec3 up = JPH::Vec3::sAxisY();
        // 外す形は、動きの向きごとに決め直す。横の動きで外した足元の形を、下の動きで通り抜けないため。
        const auto begin = [&](JPH::Vec3Arg direction) {
            self.passed_shapes.clear();
            self.move_direction = direction;
        };

        // 上、横、下の順に分けて動かす。当たった所を、法線ではなく動きの向きで決めるため。
        if (displacement.y > 0.0f)
        {
            begin(up);
            update(JPH::Vec3(0.0f, displacement.y, 0.0f));
            self.Collect(up, self.contacts, [](const JPH::CharacterContact&) { return CharacterContactSide::Above; });
        }

        const JPH::Vec3 horizontal(displacement.x, 0.0f, displacement.z);
        const float horizontal_length = horizontal.Length();
        if (horizontal_length > 0.0f)
        {
            const JPH::Vec3 direction = horizontal / horizontal_length;
            // 段は、動く前に足元が床に触れていたときだけ上る。前の Move の接触は、位置が違うので使わない。
            bool was_on_floor = false;
            begin(direction);
            if (self.desc.step_offset > 0.0f)
            {
                character.RefreshContacts(broad_phase_filter, object_filter, body_filter, shape_filter, allocator);
                was_on_floor = self.IsOnFloor();
            }
            const JPH::Vec3 start = JPH::Vec3(character.GetPosition());
            update(horizontal);
            self.Collect(direction, self.horizontal_contacts, [&](const JPH::CharacterContact& contact) {
                return character.IsSlopeTooSteep(contact.mSurfaceNormal) ? CharacterContactSide::Sides
                                                                         : CharacterContactSide::Below;
            });
            const float blocked = horizontal_length - (JPH::Vec3(character.GetPosition()) - start).Dot(direction);
            JPH::Vec3 step_normal = JPH::Vec3::sZero();
            bool has_stepped = false;
            if (was_on_floor && blocked > MIN_BLOCKED_DISTANCE && self.FindStepNormal(direction, step_normal))
            {
                const float test_length =
                    (self.desc.radius + self.desc.skin_width) * (1.0f - std::sin(GetSlopeRadians(self.desc))) +
                    STEP_FORWARD_MARGIN;
                has_stepped = character.WalkStairs(1.0f, up * (self.desc.step_offset + self.desc.skin_width),
                                                   direction * std::max(blocked, STEP_FORWARD_MARGIN),
                                                   -step_normal * test_length, JPH::Vec3::sZero(), broad_phase_filter,
                                                   object_filter, body_filter, shape_filter, allocator);
                character.SetLinearVelocity(JPH::Vec3::sZero());
            }
            if (has_stepped)
            {
                // 上った段の縦の面を、横に数えない。着いた面だけを下に数える。
                self.Collect(-up, self.contacts,
                             [](const JPH::CharacterContact&) { return CharacterContactSide::Below; });
            }
            else
            {
                const size_t room = MAX_CONTACTS - self.contacts.size();
                const size_t count = std::min(room, self.horizontal_contacts.size());
                self.contacts.insert(self.contacts.end(), self.horizontal_contacts.begin(),
                                     self.horizontal_contacts.begin() + static_cast<ptrdiff_t>(count));
            }
        }

        if (displacement.y < 0.0f)
        {
            begin(-up);
            // 下の動きは Update を通らない。ここで、下の向きで外す体を決める。横に重なった Dynamic の体を
            // 外さないと、下の分が全部消える。動く床が下から重なったときも、ここで押し出す。
            update(JPH::Vec3::sZero());
            // 下の分を Update に入れると、坂を滑り、フレームの長さで位置が変わる。最初に触れた所で止める。
            const JPH::Vec3 down(0.0f, displacement.y, 0.0f);
            if (character.StickToFloor(down, broad_phase_filter, object_filter, body_filter, shape_filter, allocator))
            {
                self.Collect(-up, self.contacts,
                             [](const JPH::CharacterContact&) { return CharacterContactSide::Below; });
            }
            else
            {
                character.SetPosition(character.GetPosition() + down);
            }
        }
        return FromJolt(JPH::Vec3(character.GetPosition()));
    }

    std::span<const CharacterContact> CharacterMover::GetContacts() const
    {
        return this->impl->contacts;
    }
}
