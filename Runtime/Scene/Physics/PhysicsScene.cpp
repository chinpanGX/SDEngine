#include "pch.h"
#include "Scene/Physics/PhysicsScene.h"

#include "Core/Log.h"
#include "Scene/EntityInfo.h"
#include "Scene/FixedStepClock.h"
#include "Scene/Hierarchy.h"
#include "Scene/Physics/BoxCollider.h"
#include "Scene/Physics/CapsuleCollider.h"
#include "Scene/Physics/CharacterController.h"
#include "Physics/MeshShape.h"
#include "Scene/Physics/ColliderShape.h"
#include "Scene/Physics/MeshCollider.h"
#include "Scene/Physics/PhysicsMaterialProvider.h"
#include "Scene/Physics/PoseInterpolation.h"
#include "Scene/Physics/Rigidbody.h"
#include "Scene/Physics/SphereCollider.h"
#include "Scene/Scene.h"
#include "Scene/TransformMath.h"

namespace SDEngine::Scene
{
    namespace
    {
        constexpr uint8_t RIGIDBODY_BIT = 0;
        constexpr uint8_t BOX_BIT = 1;
        constexpr uint8_t SPHERE_BIT = 2;
        constexpr uint8_t CAPSULE_BIT = 3;
        constexpr uint8_t MESH_BIT = 4;
        constexpr uint8_t CHARACTER_BIT = 5;
        constexpr std::array<std::string_view, 6> COMPONENT_NAMES{
            "Rigidbody", "BoxCollider", "SphereCollider", "CapsuleCollider", "MeshCollider", "CharacterController"};
        // 形を作り直す差の下限（大きさに対する割合）。float の行列を数段掛けた丸めの差（約 1e-6）の 10 倍。
        // 親が回るたびに、丸めの差だけで形を作り直すのを防ぐ。
        constexpr float SHAPE_TOLERANCE = 1.0e-5f;

        [[nodiscard]] std::string_view GetReason(PhysicsProblem problem)
        {
            switch (problem)
            {
            case PhysicsProblem::NotPositive:
                return "大きさが 0 以下";
            case PhysicsProblem::NotFinite:
                return "数でない値か無限大";
            case PhysicsProblem::MassNotPositive:
                return "質量が 0 以下";
            case PhysicsProblem::ParentScaleZero:
                return "親の拡大が 0";
            case PhysicsProblem::TriangleTrigger:
                return "Convex がオフの Mesh Collider は、Trigger にできない";
            case PhysicsProblem::TriangleOnDynamic:
                return "Convex がオフの Mesh Collider は、Is Kinematic がオフの Rigidbody に使えない";
            case PhysicsProblem::None:
                break;
            }
            return "";
        }

        [[nodiscard]] bool IsSamePose(const Physics::BodyPose& a, const Physics::BodyPose& b)
        {
            // 「同じ入力から同じ計算で出た値か」を見たいので、誤差を許さずにビットで比べる。
            return std::memcmp(&a, &b, sizeof(Physics::BodyPose)) == 0;
        }

        [[nodiscard]] Physics::BodyPose ReadLocalPose(const Entity& entity)
        {
            const Transform& transform = entity.Read<Transform>();
            return {transform.local_position, transform.local_rotation};
        }

        void WriteLocalPose(const Entity& entity, const Physics::BodyPose& pose)
        {
            Transform& transform = entity.Get<Transform>();
            transform.local_position = pose.position;
            transform.local_rotation = pose.rotation;
        }

        // 今の部品の値で決める補間。物理が動かさない体は、補間しない。
        [[nodiscard]] RigidbodyInterpolation GetInterpolation(const Entity& entity)
        {
            if (!entity.IsValid() || !entity.Has<Rigidbody>())
            {
                return RigidbodyInterpolation::None;
            }
            const Rigidbody& rigidbody = entity.Read<Rigidbody>();
            const bool is_fixed = rigidbody.freeze_position_x && rigidbody.freeze_position_y &&
                                  rigidbody.freeze_position_z && rigidbody.freeze_rotation_x &&
                                  rigidbody.freeze_rotation_y && rigidbody.freeze_rotation_z;
            return rigidbody.is_kinematic || is_fixed ? RigidbodyInterpolation::None : rigidbody.interpolate;
        }

        // 今の親が、最後の刻みの親と同じか。
        [[nodiscard]] bool HasStepParent(const PhysicsNode& node, std::span<const PhysicsNode> nodes)
        {
            const bool has_parent = node.entity.Has<Parent>();
            if (node.parent < 0 || !has_parent)
            {
                return node.parent < 0 && !has_parent;
            }
            return node.entity.Read<Parent>().parent == nodes[static_cast<size_t>(node.parent)].guid;
        }

        [[nodiscard]] bool IsSameProperties(const Physics::BodyDesc& a, const Physics::BodyDesc& b)
        {
            return a.motion == b.motion && a.mass == b.mass && a.linear_damping == b.linear_damping &&
                   a.angular_damping == b.angular_damping && a.use_gravity == b.use_gravity &&
                   a.is_continuous == b.is_continuous && a.freeze_position == b.freeze_position &&
                   a.freeze_rotation == b.freeze_rotation;
        }

        [[nodiscard]] float MaxAbs(const Vector3& value)
        {
            return std::max({std::abs(value.x), std::abs(value.y), std::abs(value.z)});
        }

        [[nodiscard]] bool IsSameShape(const Physics::ShapeDesc& a, const Physics::ShapeDesc& b)
        {
            if (a.type != b.type || a.layer != b.layer || a.is_trigger != b.is_trigger)
            {
                return false;
            }
            float extent = 0.0f;
            float difference = 0.0f;
            if (a.type == Physics::ShapeType::Box)
            {
                extent = MaxAbs(a.half_extents);
                difference = MaxAbs({a.half_extents.x - b.half_extents.x, a.half_extents.y - b.half_extents.y,
                                     a.half_extents.z - b.half_extents.z});
            }
            else if (a.type == Physics::ShapeType::Mesh)
            {
                // 拡大は形に入っている。同じメッシュと拡大なら、同じ形を引く。
                if (a.mesh != b.mesh)
                {
                    return false;
                }
                if (a.mesh != nullptr)
                {
                    const Bounds& bounds = a.mesh->GetBounds();
                    extent = std::max(MaxAbs({bounds.min.x, bounds.min.y, bounds.min.z}),
                                      MaxAbs({bounds.max.x, bounds.max.y, bounds.max.z}));
                }
            }
            else
            {
                extent = a.radius + (a.type == Physics::ShapeType::Capsule ? a.half_height : 0.0f);
                difference = std::abs(a.radius - b.radius);
                if (a.type == Physics::ShapeType::Capsule)
                {
                    difference = std::max(difference, std::abs(a.half_height - b.half_height));
                }
            }
            if (difference > SHAPE_TOLERANCE * extent)
            {
                return false;
            }
            const float position_difference =
                MaxAbs({a.position.x - b.position.x, a.position.y - b.position.y, a.position.z - b.position.z});
            if (position_difference > SHAPE_TOLERANCE * std::max(extent, MaxAbs(a.position)))
            {
                return false;
            }
            // q と -q は同じ回転。
            const float dot = a.rotation.x * b.rotation.x + a.rotation.y * b.rotation.y + a.rotation.z * b.rotation.z +
                              a.rotation.w * b.rotation.w;
            const float sign = dot < 0.0f ? -1.0f : 1.0f;
            const float rotation_difference =
                std::max({std::abs(a.rotation.x - sign * b.rotation.x), std::abs(a.rotation.y - sign * b.rotation.y),
                          std::abs(a.rotation.z - sign * b.rotation.z), std::abs(a.rotation.w - sign * b.rotation.w)});
            return rotation_difference <= SHAPE_TOLERANCE;
        }

        [[nodiscard]] Physics::BodyDesc MakeBodyDesc(const Rigidbody& rigidbody)
        {
            Physics::BodyDesc desc;
            desc.motion = rigidbody.is_kinematic ? Physics::BodyMotion::Kinematic : Physics::BodyMotion::Dynamic;
            desc.mass = rigidbody.mass;
            desc.linear_damping = std::max(0.0f, rigidbody.linear_damping);
            desc.angular_damping = std::max(0.0f, rigidbody.angular_damping);
            desc.use_gravity = rigidbody.use_gravity;
            desc.is_continuous = rigidbody.collision_detection == CollisionDetectionMode::Continuous;
            desc.freeze_position = {rigidbody.freeze_position_x, rigidbody.freeze_position_y,
                                    rigidbody.freeze_position_z};
            desc.freeze_rotation = {rigidbody.freeze_rotation_x, rigidbody.freeze_rotation_y,
                                    rigidbody.freeze_rotation_z};
            return desc;
        }

        // 体の拡大とゆがみ。ワールドの行列から、平行移動とワールドの回転を取り除く。
        // Collider と体のワールドの行列の差からは作らない。原点から遠いと、誤差が増えるため。
        [[nodiscard]] DirectX::XMFLOAT4X4 MakeBodyScale(const PhysicsNode& node)
        {
            DirectX::XMFLOAT4X4 linear = node.world;
            linear._41 = 0.0f;
            linear._42 = 0.0f;
            linear._43 = 0.0f;
            DirectX::XMFLOAT4X4 inverse_rotation;
            DirectX::XMStoreFloat4x4(
                &inverse_rotation,
                DirectX::XMMatrixRotationQuaternion(DirectX::XMQuaternionInverse(DirectX::XMVectorSet(
                    node.world_rotation.x, node.world_rotation.y, node.world_rotation.z, node.world_rotation.w))));
            return MultiplyMatrices(linear, inverse_rotation);
        }

        // 動き方が変わると、力、速度、行き先、眠りは捨てる。すぐ移した先は、もう移し終わった扱いなので残す。
        void SetEarlyKinematic(EarlyMotion& motion, bool is_kinematic)
        {
            if (motion.is_kinematic != is_kinematic)
            {
                motion = EarlyMotion{.is_kinematic = is_kinematic,
                                     .placed_position = motion.placed_position,
                                     .placed_rotation = motion.placed_rotation};
            }
        }

        [[nodiscard]] constexpr Physics::ShapeType GetColliderType(const BoxCollider&)
        {
            return Physics::ShapeType::Box;
        }

        [[nodiscard]] constexpr Physics::ShapeType GetColliderType(const SphereCollider&)
        {
            return Physics::ShapeType::Sphere;
        }

        [[nodiscard]] constexpr Physics::ShapeType GetColliderType(const CapsuleCollider&)
        {
            return Physics::ShapeType::Capsule;
        }

        [[nodiscard]] constexpr Physics::ShapeType GetColliderType(const MeshCollider&)
        {
            return Physics::ShapeType::Mesh;
        }

        [[nodiscard]] uint32_t GetLayer(const Entity& entity)
        {
            if (!entity.Has<EntityInfo>())
            {
                return 0;
            }
            const int32_t layer = entity.Read<EntityInfo>().layer;
            return layer >= 0 && layer < static_cast<int32_t>(Asset::LAYER_COUNT) ? static_cast<uint32_t>(layer) : 0u;
        }
    }

    PhysicsScene::PhysicsScene() : world(Physics::PhysicsWorldDesc{}), characters(world, next_mark)
    {
        // 当たる数がこれを超えるまで、検索はヒープを確保しない。
        this->query_buffers.hits.reserve(QUERY_BUFFER_COUNT);
        this->query_buffers.overlaps.reserve(QUERY_BUFFER_COUNT);
        this->query_buffers.entries.reserve(QUERY_BUFFER_COUNT);
    }

    PhysicsScene::~PhysicsScene() = default;

    Physics::PhysicsWorld& PhysicsScene::GetWorld()
    {
        return this->world;
    }

    std::optional<Physics::BodyId> PhysicsScene::FindBody(const Guid& entity) const
    {
        const auto found = this->records.find(entity);
        if (found == this->records.end())
        {
            return std::nullopt;
        }
        return found->second.id;
    }

    std::optional<RigidbodyBody> PhysicsScene::FindRigidbody(const Guid& entity) const
    {
        const auto found = this->records.find(entity);
        if (found == this->records.end() || !found->second.is_rigidbody)
        {
            return std::nullopt;
        }
        return RigidbodyBody{found->second.id, found->second.desc.motion};
    }

    void PhysicsScene::SyncMotion(const Guid& entity, bool is_kinematic)
    {
        BodyRecord& record = this->records.at(entity);
        const Physics::BodyMotion motion = is_kinematic ? Physics::BodyMotion::Kinematic : Physics::BodyMotion::Dynamic;
        if (record.desc.motion != motion)
        {
            // ほかの値は、使えるかをまだ調べていないので、次の刻みに任せる。
            Physics::BodyDesc desc = record.desc;
            desc.motion = motion;
            this->ChangeProperties(record, desc);
        }
    }

    const EarlyMotion* PhysicsScene::FindEarlyMotion(const Guid& entity) const
    {
        const auto found = this->early_motions.find(entity);
        return found == this->early_motions.end() ? nullptr : &found->second;
    }

    EarlyMotion& PhysicsScene::GetEarlyMotion(const Guid& entity, bool is_kinematic)
    {
        EarlyMotion& motion =
            this->early_motions.try_emplace(entity, EarlyMotion{.is_kinematic = is_kinematic}).first->second;
        SetEarlyKinematic(motion, is_kinematic);
        return motion;
    }

    bool PhysicsScene::MarkWarning(RigidbodyWarning warning)
    {
        const uint8_t bit = static_cast<uint8_t>(1u << static_cast<uint32_t>(warning));
        const bool is_first = (this->reported_warnings & bit) == 0;
        this->reported_warnings |= bit;
        return is_first;
    }

    void PhysicsScene::Step(Scene& scene, float delta_seconds)
    {
        BodyLayout& layout = this->step_layout;
        ++this->stamp;
        // このあとの検索は、物理の部品がもう一度変わるまで、階層を回らない。
        this->synced_revision = scene.GetPhysicsRevision();
        layout.hierarchy.Build(scene);
        this->CollectBodies(layout, false);
        SortShapes(layout);
        // 消す、変える、足すの順にする。体の上限に空きを作ってから足す。足す順は階層だけで決まり、同じシーンで
        // 同じ結果になる。
        // どの段でも、今の体のあとにキャラクターを扱う。
        this->RemoveStaleBodies(layout);
        this->characters.RemoveUnused();
        this->ResolveSurfaces(layout, false);
        this->UpdateBodies(layout);
        this->characters.UpdateBodies(false, this->step_end_revision);
        this->AddBodies(layout);
        this->characters.AddBodies();
        this->ApplyEarlyMotion(layout, false);
        for (const BodySlot& slot : layout.slots)
        {
            if (slot.record != nullptr)
            {
                slot.record->previous_pose = this->world.GetBodyPose(slot.record->id);
                // 知らせの相対速度と、眠った組の判定は、刻みの始めの値を使う。
                slot.record->step_velocity = this->world.GetBodyVelocity(slot.record->id).linear;
                slot.record->was_active = this->world.IsBodyActive(slot.record->id);
            }
        }
        this->world.Step(delta_seconds);
        this->AddPushOutVelocity(delta_seconds);
        this->events.Step(*this, this->world.GetContacts());
        this->step_end_revision = TrackedBool::GetLatestRevision();
        this->WriteTransforms();
        this->RecordStepTransforms();
    }

    void PhysicsScene::AddPushOutVelocity(float delta_seconds)
    {
        // Jolt は、重なりを位置だけで少しずつ直す。そのままだと、押し出された体は、離れた所で止まる。
        // キャラクターに重なった Dynamic の体の決まりは、ここだけにある。
        // - 近づいて当たった体は、離れるまで押し出さない。当たった勢いのめり込みは Jolt が直す。押し出すと、
        //   Bounciness 0 の体が跳ね返る。
        // - ほかの重なった体は、1 刻みに MAX_PUSH_SPEED の速さまで位置を押し出し、離れる向きの速度を
        //   PUSH_OUT_SPEED まで上げる。どちらも Unity で測った値。
        // Jolt が許すめり込み（0.02）の近くでは押し出さない。キャラクターに乗っただけの体が跳ねるため。
        constexpr float MIN_DEPTH = 0.04f;
        constexpr float MAX_PUSH_SPEED = 10.0f;
        constexpr float PUSH_OUT_SPEED = 1.2f;
        // 刻みの始めの速度で、1 刻みにこれより近づく体を、近づいて当たったとみなす。
        constexpr float MIN_APPROACH = 1.0e-4f;
        // これより短い押し出しは、位置を書かない。
        constexpr float MIN_PUSH = 1.0e-5f;
        for (const Physics::ContactInfo& contact : this->world.GetContacts())
        {
            if (contact.is_trigger)
            {
                continue;
            }
            const bool is_a_character = this->characters.FindUsableEntity(contact.body_a).has_value();
            const bool is_b_character = this->characters.FindUsableEntity(contact.body_b).has_value();
            if (is_a_character == is_b_character)
            {
                continue;
            }
            const Physics::BodyId body = is_a_character ? contact.body_b : contact.body_a;
            const auto entity = this->body_entities.find(body.value);
            if (entity == this->body_entities.end())
            {
                continue;
            }
            const auto found = this->records.find(entity->second);
            if (found == this->records.end() || found->second.desc.motion != Physics::BodyMotion::Dynamic)
            {
                continue;
            }
            BodyRecord& record = found->second;
            // normal は b から a への向き。away は、キャラクターから離れる向き。
            const float sign = is_a_character ? -1.0f : 1.0f;
            const Vector3 away{contact.normal.x * sign, contact.normal.y * sign, contact.normal.z * sign};
            const auto dot = [&away](const Vector3& value) {
                return value.x * away.x + value.y * away.y + value.z * away.z;
            };
            // 前の刻みに触れていなければ、新しい触れ方として決め直す。
            if (record.character_touch_stamp == 0 || record.character_touch_stamp + 1 < this->stamp)
            {
                record.has_hit_character_by_speed = -dot(record.step_velocity) * delta_seconds > MIN_APPROACH;
            }
            record.character_touch_stamp = this->stamp;
            if (record.has_hit_character_by_speed || contact.penetration_depth < MIN_DEPTH)
            {
                continue;
            }
            // 位置の変化から、速度で動いた分を引くと、Jolt が位置の直しで押し出した分が残る。
            Physics::BodyPose pose = this->world.GetBodyPose(body);
            const Vector3& previous = record.previous_pose.position;
            Physics::BodyVelocity velocity = this->world.GetBodyVelocity(body);
            const float pushed = dot({pose.position.x - previous.x - velocity.linear.x * delta_seconds,
                                      pose.position.y - previous.y - velocity.linear.y * delta_seconds,
                                      pose.position.z - previous.z - velocity.linear.z * delta_seconds});
            const float push = std::min(contact.penetration_depth, MAX_PUSH_SPEED * delta_seconds) - pushed;
            // 位置を直接書くので、Freeze Position の軸は、ここで消す。
            const std::array<bool, 3>& frozen = record.desc.freeze_position;
            const Vector3 offset{frozen[0] ? 0.0f : away.x * push, frozen[1] ? 0.0f : away.y * push,
                                 frozen[2] ? 0.0f : away.z * push};
            const float length = std::sqrt(offset.x * offset.x + offset.y * offset.y + offset.z * offset.z);
            if (push > 0.0f && length > MIN_PUSH)
            {
                // 押し出す先に Static か Kinematic の体があれば、手前で止める。位置を書くと、床や壁の中へ入るため。
                const Vector3 direction{offset.x / length, offset.y / length, offset.z / length};
                const float free = this->world.GetFreeDistance(body, direction, length);
                if (free > MIN_PUSH)
                {
                    pose.position.x += direction.x * free;
                    pose.position.y += direction.y * free;
                    pose.position.z += direction.z * free;
                    this->world.SetBodyPose(body, pose);
                }
            }
            // 足さずに、下限にする。重なっているあいだ、刻みのたびに速くならないようにするため。
            const float added = PUSH_OUT_SPEED - dot(velocity.linear);
            if (added > 0.0f)
            {
                velocity.linear.x += away.x * added;
                velocity.linear.y += away.y * added;
                velocity.linear.z += away.z * added;
                this->world.SetBodyVelocity(body, velocity);
            }
        }
    }

    void PhysicsScene::WriteDisplayPoses(const FixedStepClock& clock)
    {
        BodyLayout& layout = this->step_layout;
        const std::span<PhysicsNode> nodes = layout.hierarchy.GetNodes();
        // 補間を切った直後は、書いた値を最後の刻みの値に戻すために、もう 1 回だけ通す。
        const bool has_work = std::ranges::any_of(layout.slots, [nodes](const BodySlot& slot) {
            return slot.is_rigidbody && slot.record != nullptr &&
                   (!IsSamePose(slot.record->written_transform, slot.record->step_transform) ||
                    GetInterpolation(nodes[slot.node].entity) != RigidbodyInterpolation::None);
        });
        if (!has_work)
        {
            return;
        }
        for (uint32_t index = 0; index < nodes.size(); ++index)
        {
            layout.hierarchy.ResetDisplayPose(index);
            const PhysicsNode& node = nodes[index];
            if (!node.entity.IsValid())
            {
                continue;
            }
            const int32_t slot_index = layout.node_slots[index];
            BodyRecord* record = nullptr;
            if (slot_index >= 0 && layout.slots[static_cast<size_t>(slot_index)].is_rigidbody &&
                node.entity.Has<Transform>())
            {
                record = layout.slots[static_cast<size_t>(slot_index)].record;
            }
            if (record != nullptr)
            {
                record->is_released =
                    record->is_released || !IsSamePose(ReadLocalPose(node.entity), record->written_transform);
                if (record->is_released)
                {
                    continue;
                }
            }

            const std::optional<Physics::BodyPose> display_pose =
                record != nullptr ? this->FindDisplayPose(node.entity, *record, clock) : std::nullopt;
            const bool is_parent_displaced = node.parent >= 0 && nodes[static_cast<size_t>(node.parent)].is_displaced;
            // 動いていない体は計算し直さない。丸めでビットが変わり、毎フレーム書くことになるため。
            const bool is_displaced = (is_parent_displaced || display_pose.has_value()) && HasStepParent(node, nodes);
            if (record == nullptr)
            {
                if (is_displaced)
                {
                    layout.hierarchy.SetDisplayPose(index, {node.local.local_position, node.local.local_rotation});
                }
                continue;
            }
            Physics::BodyPose local_pose = record->step_transform;
            if (is_displaced)
            {
                // 親は今の Transform ではなく見せる姿勢で見る。スクリプトが親を動かしたときに、子が付いて動くように。
                local_pose = layout.hierarchy.ToDisplayLocalPose(index, display_pose.value_or(record->seen));
                layout.hierarchy.SetDisplayPose(index, local_pose);
            }
            if (!IsSamePose(local_pose, record->written_transform))
            {
                WriteLocalPose(node.entity, local_pose);
                record->written_transform = local_pose;
            }
        }
    }

    std::optional<Physics::BodyPose> PhysicsScene::FindDisplayPose(const Entity& entity, const BodyRecord& record,
                                                                   const FixedStepClock& clock) const
    {
        switch (GetInterpolation(entity))
        {
        case RigidbodyInterpolation::Interpolate:
            if (IsSamePose(record.previous_pose, record.seen))
            {
                return std::nullopt;
            }
            return InterpolatePose(record.previous_pose, record.seen, clock.GetAlpha());
        case RigidbodyInterpolation::Extrapolate: {
            const Physics::BodyVelocity velocity = this->world.GetBodyVelocity(record.id);
            if (velocity.linear == Vector3{} && velocity.angular == Vector3{})
            {
                return std::nullopt;
            }
            return ExtrapolatePose(record.seen, velocity, this->world.GetBodyCenterOfMass(record.id),
                                   clock.GetAccumulatedSeconds());
        }
        case RigidbodyInterpolation::None:
            break;
        }
        return std::nullopt;
    }

    void PhysicsScene::RestoreStepPoses()
    {
        BodyLayout& layout = this->step_layout;
        const std::span<PhysicsNode> nodes = layout.hierarchy.GetNodes();
        for (const BodySlot& slot : layout.slots)
        {
            const Entity& entity = nodes[slot.node].entity;
            // 消えたエンティティの記録は、次の Step が消すまで残る。
            if (!slot.is_rigidbody || slot.record == nullptr || slot.record->is_released || !entity.IsValid() ||
                !entity.Has<Transform>())
            {
                continue;
            }
            BodyRecord& record = *slot.record;
            if (!IsSamePose(ReadLocalPose(entity), record.written_transform))
            {
                record.is_released = true;
            }
            else if (!IsSamePose(record.written_transform, record.step_transform))
            {
                // 計算し直さずに、覚えた値を書く。ビットまで同じなら、Step が体を移さないため。
                WriteLocalPose(entity, record.step_transform);
                record.written_transform = record.step_transform;
            }
        }
    }

    void PhysicsScene::RemoveDestroyedBodies(Scene& scene)
    {
        BodyLayout& layout = this->step_layout;
        const std::span<PhysicsNode> nodes = layout.hierarchy.GetNodes();
        // スロットは記録を指すので、記録を消す前に外す。外したスロットは、補間と書き戻しが飛ばす。
        for (BodySlot& slot : layout.slots)
        {
            if (slot.record != nullptr && !scene.FindEntity(nodes[slot.node].guid).has_value())
            {
                slot.record = nullptr;
            }
        }
        std::erase_if(this->records, [this, &scene](const auto& item) {
            if (scene.FindEntity(item.first).has_value())
            {
                return false;
            }
            this->world.RemoveBody(item.second.id);
            this->body_entities.erase(item.second.id.value);
            return true;
        });
        std::erase_if(this->reports, [&scene](const auto& item) { return !scene.FindEntity(item.first).has_value(); });
        std::erase_if(this->early_motions,
                      [&scene](const auto& item) { return !scene.FindEntity(item.first).has_value(); });
        this->characters.RemoveDestroyed(scene);
        this->events.RemoveDestroyed(scene);
    }

    void PhysicsScene::ApplySettings(const Asset::PhysicsManagerSettings& settings)
    {
        if (!this->has_applied_settings || this->applied_gravity != settings.gravity)
        {
            this->world.SetGravity(settings.gravity);
            this->applied_gravity = settings.gravity;
        }
        if (!this->has_applied_settings || this->applied_matrix != settings.layer_collision_matrix)
        {
            this->world.SetLayerCollisionMatrix(settings.layer_collision_matrix);
            this->applied_matrix = settings.layer_collision_matrix;
        }
        this->has_applied_settings = true;
    }

    template <typename Collider>
    void PhysicsScene::CollectCollider(BodyLayout& layout, bool is_query, uint32_t node_index, uint8_t bit,
                                       uint8_t& problems, PhysicsProblem& reason)
    {
        const std::span<PhysicsNode> nodes = layout.hierarchy.GetNodes();
        const PhysicsNode& node = nodes[node_index];
        if (!node.entity.Has<Collider>())
        {
            return;
        }
        const Collider& collider = node.entity.Read<Collider>();
        if (!collider.enabled)
        {
            return;
        }
        if constexpr (std::same_as<Collider, MeshCollider>)
        {
            const Rigidbody* const owner =
                node.owner >= 0 ? &nodes[static_cast<size_t>(node.owner)].entity.Read<Rigidbody>() : nullptr;
            const MeshColliderProblem pair_problem = GetMeshColliderProblem(collider, owner);
            if (pair_problem != MeshColliderProblem::None)
            {
                problems = static_cast<uint8_t>(problems | (1u << bit));
                reason = pair_problem == MeshColliderProblem::TriangleTrigger ? PhysicsProblem::TriangleTrigger
                                                                              : PhysicsProblem::TriangleOnDynamic;
                return;
            }
        }
        const uint32_t owner_index = node.owner >= 0 ? static_cast<uint32_t>(node.owner) : node_index;
        int32_t slot_index = layout.node_slots[owner_index];
        const bool is_rigidbody = slot_index >= 0 && layout.slots[static_cast<size_t>(slot_index)].is_rigidbody;
        const Physics::ShapeType type = GetColliderType(collider);
        // 検索では、前からある Collider を、最後に合わせたときの位置のまま作り直す。Transform の書き換えは、
        // 次の刻みで効かせるため。覚えた行列を使うので、今の Transform が数でない値かは見ない。
        const ShapeSource* const previous =
            is_query ? this->FindSource(nodes[owner_index].guid, is_rigidbody, node.guid, type) : nullptr;
        if (previous == nullptr && !node.is_finite)
        {
            problems = static_cast<uint8_t>(problems | (1u << bit));
            reason = PhysicsProblem::NotFinite;
            return;
        }
        const DirectX::XMFLOAT4X4 body_scale =
            slot_index >= 0 ? layout.slots[static_cast<size_t>(slot_index)].body_scale : MakeBodyScale(node);
        // 行ベクトルの決まりなので、子の側の行列を左に置く。
        const DirectX::XMFLOAT4X4 matrix =
            previous != nullptr ? previous->matrix : MultiplyMatrices(node.chain, body_scale);
        const auto shape = MakeShapeDesc(collider, matrix);
        if (!shape.has_value())
        {
            // 読めないメッシュの警告は、形を引く側が出す。空のメッシュは警告しない。
            if (shape.error() == ColliderProblem::NoShape)
            {
                return;
            }
            problems = static_cast<uint8_t>(problems | (1u << bit));
            reason =
                shape.error() == ColliderProblem::NotFinite ? PhysicsProblem::NotFinite : PhysicsProblem::NotPositive;
            return;
        }
        if (slot_index < 0)
        {
            // 使える Rigidbody が自分にも祖先にも無い Collider は、エンティティごとに動かない体になる。
            slot_index = static_cast<int32_t>(layout.slots.size());
            layout.node_slots[node_index] = slot_index;
            layout.slots.push_back(BodySlot{.node = node_index, .is_rigidbody = false, .body_scale = body_scale});
        }
        if (is_query && owner_index != node_index)
        {
            // 親を変えて、祖先の体に付いた Collider。前の動かない体には、もう Collider が残らない。
            const auto own = this->records.find(node.guid);
            if (own != this->records.end() && !own->second.is_rigidbody)
            {
                this->moved_bodies.push_back(node.guid);
            }
        }
        PendingShape pending{.slot = static_cast<uint32_t>(slot_index),
                             .shape = *shape,
                             .material = collider.material,
                             .source = ShapeSource{node.guid, type, matrix, true}};
        pending.source.revision = std::max(collider.enabled.GetRevision(), node.active_revision);
        pending.shape.layer = GetLayer(node.entity);
        pending.shape.is_trigger = collider.is_trigger;
        layout.pending_shapes.push_back(pending);
    }

    void PhysicsScene::CollectBodies(BodyLayout& layout, bool is_query)
    {
        const std::span<PhysicsNode> nodes = layout.hierarchy.GetNodes();
        layout.slots.clear();
        layout.pending_shapes.clear();
        layout.node_slots.assign(nodes.size(), -1);
        this->characters.BeginCollect();
        size_t seen_reports = 0;
        for (uint32_t index = 0; index < nodes.size(); ++index)
        {
            const PhysicsNode& node = nodes[index];
            if (!node.is_active)
            {
                continue;
            }
            uint8_t problems = 0;
            std::array<PhysicsProblem, 6> reasons{};
            if (node.has_rigidbody)
            {
                layout.node_slots[index] = static_cast<int32_t>(layout.slots.size());
                layout.slots.push_back(
                    BodySlot{.node = index, .is_rigidbody = true, .body_scale = MakeBodyScale(node)});
            }
            else if (node.rigidbody_problem != PhysicsProblem::None)
            {
                problems = static_cast<uint8_t>(1u << RIGIDBODY_BIT);
                reasons[RIGIDBODY_BIT] = node.rigidbody_problem;
            }
            this->CollectCollider<BoxCollider>(layout, is_query, index, BOX_BIT, problems, reasons[BOX_BIT]);
            this->CollectCollider<SphereCollider>(layout, is_query, index, SPHERE_BIT, problems, reasons[SPHERE_BIT]);
            this->CollectCollider<CapsuleCollider>(layout, is_query, index, CAPSULE_BIT, problems,
                                                   reasons[CAPSULE_BIT]);
            this->CollectCollider<MeshCollider>(layout, is_query, index, MESH_BIT, problems, reasons[MESH_BIT]);
            reasons[CHARACTER_BIT] = this->characters.Collect(nodes, index, GetLayer(node.entity));
            if (reasons[CHARACTER_BIT] != PhysicsProblem::None)
            {
                problems |= static_cast<uint8_t>(1u << CHARACTER_BIT);
            }
            // 検索では警告を出さず、次の刻みで出す。印の表が、同じ変更で 2 回動かないようにするため。
            if (is_query)
            {
                continue;
            }
            if (problems != 0 || !this->reports.empty())
            {
                this->UpdateReports(node, problems, reasons);
                seen_reports += problems != 0 ? 1u : 0u;
            }
        }
        // 消えたエンティティと、非アクティブになったエンティティの印を捨てる。戻ったときに、もう一度出すため。
        if (!is_query && seen_reports != this->reports.size())
        {
            std::erase_if(this->reports, [this](const auto& item) { return item.second.stamp != this->stamp; });
        }
    }

    void PhysicsScene::UpdateReports(const PhysicsNode& node, uint8_t problems, std::span<const PhysicsProblem> reasons)
    {
        const Guid guid = node.entity.GetGuid();
        const auto found = this->reports.find(guid);
        const uint8_t reported = found != this->reports.end() ? found->second.mask : uint8_t{0};
        if (problems == 0)
        {
            if (found != this->reports.end())
            {
                this->reports.erase(found);
            }
            return;
        }
        const uint8_t added = static_cast<uint8_t>(problems & ~reported);
        if (added != 0)
        {
            const std::string_view name =
                node.entity.Has<EntityInfo>() ? std::string_view(node.entity.Read<EntityInfo>().name) : "";
            for (uint8_t bit = 0; bit < COMPONENT_NAMES.size(); ++bit)
            {
                if ((added & (1u << bit)) != 0)
                {
                    LogWarning("Physics", std::format("{} の {} を使わない: {}", name, COMPONENT_NAMES[bit],
                                                      GetReason(reasons[bit])));
                }
            }
        }
        if (found != this->reports.end())
        {
            found->second = Report{problems, this->stamp};
        }
        else
        {
            this->reports.emplace(guid, Report{problems, this->stamp});
        }
    }

    void PhysicsScene::SortShapes(BodyLayout& layout)
    {
        // 階層の順に集めた形を、体ごとにまとめ直す。体の中の順は、階層の順のまま。
        layout.shape_cursors.assign(layout.slots.size(), 0);
        for (const PendingShape& pending : layout.pending_shapes)
        {
            ++layout.slots[pending.slot].shape_count;
        }
        uint32_t begin = 0;
        for (size_t index = 0; index < layout.slots.size(); ++index)
        {
            layout.slots[index].shape_begin = begin;
            layout.shape_cursors[index] = begin;
            begin += layout.slots[index].shape_count;
        }
        layout.sorted_shapes.resize(layout.pending_shapes.size());
        layout.sorted_materials.resize(layout.pending_shapes.size());
        layout.sorted_sources.resize(layout.pending_shapes.size());
        for (const PendingShape& pending : layout.pending_shapes)
        {
            const uint32_t index = layout.shape_cursors[pending.slot]++;
            layout.sorted_shapes[index] = pending.shape;
            layout.sorted_materials[index] = pending.material;
            layout.sorted_sources[index] = pending.source;
        }
    }

    void PhysicsScene::ResolveSurfaces(BodyLayout& layout, bool is_query)
    {
        IPhysicsMaterialProvider* const provider = GetPhysicsMaterialProvider();
        // 実体の版は 1 から始まるので、入口があとからできても、版の違いで見つかる。
        const uint64_t revision = provider != nullptr ? provider->GetRevision() : 0;
        const bool is_revision_changed = revision != this->material_revision;
        // 検索では、切った Collider の形が集まらず、前の値のまま世界に残る。検索が版を覚えると、
        // 次の刻みがその形を引き直さない。
        if (!is_query)
        {
            this->material_revision = revision;
        }
        for (const BodySlot& slot : layout.slots)
        {
            for (uint32_t i = 0; i < slot.shape_count; ++i)
            {
                const AssetRef& material = layout.sorted_materials[slot.shape_begin + i];
                Physics::ShapeDesc& shape = layout.sorted_shapes[slot.shape_begin + i];
                // 参照を替えただけでは版が増えないので、参照も比べる。
                if (!is_revision_changed && slot.record != nullptr && i < slot.record->materials.size() &&
                    slot.record->materials[i] == material)
                {
                    shape.surface = slot.record->shapes[i].surface;
                }
                else if (provider != nullptr)
                {
                    shape.surface = provider->Find(material);
                }
            }
        }
    }

    std::span<const Physics::ShapeDesc> PhysicsScene::GetShapes(const BodyLayout& layout, const BodySlot& slot)
    {
        return std::span<const Physics::ShapeDesc>(layout.sorted_shapes).subspan(slot.shape_begin, slot.shape_count);
    }

    void PhysicsScene::RemoveStaleBodies(BodyLayout& layout)
    {
        const std::span<PhysicsNode> nodes = layout.hierarchy.GetNodes();
        size_t kept = 0;
        for (BodySlot& slot : layout.slots)
        {
            const auto found = this->records.find(nodes[slot.node].entity.GetGuid());
            if (found == this->records.end())
            {
                continue;
            }
            if (found->second.is_rigidbody != slot.is_rigidbody)
            {
                // 動く体と動かない体の入れ替わりは、消して足し直す。速度は 0 から始まる。
                this->world.RemoveBody(found->second.id);
                this->body_entities.erase(found->second.id.value);
                this->records.erase(found);
                continue;
            }
            found->second.stamp = this->stamp;
            slot.record = &found->second;
            ++kept;
        }
        if (kept == this->records.size())
        {
            return;
        }
        for (auto it = this->records.begin(); it != this->records.end();)
        {
            if (it->second.stamp != this->stamp)
            {
                this->world.RemoveBody(it->second.id);
                this->body_entities.erase(it->second.id.value);
                it = this->records.erase(it);
            }
            else
            {
                ++it;
            }
        }
    }

    void PhysicsScene::UpdateBodies(BodyLayout& layout)
    {
        const std::span<PhysicsNode> nodes = layout.hierarchy.GetNodes();
        for (const BodySlot& slot : layout.slots)
        {
            if (slot.record == nullptr)
            {
                continue;
            }
            BodyRecord& record = *slot.record;
            if (slot.is_rigidbody)
            {
                const Rigidbody& rigidbody = nodes[slot.node].entity.Read<Rigidbody>();
                const Physics::BodyDesc desc = MakeBodyDesc(rigidbody);
                if (!IsSameProperties(desc, record.desc))
                {
                    this->ChangeProperties(record, desc);
                }
                // 変えて戻したときも、触れている組を新しい組にする。世界の動き方とは比べない。刻みの前に、
                // スクリプトの命令と検索が、世界の動き方を先に合わせることがあるため。
                if (rigidbody.is_kinematic.GetRevision() > std::max(this->step_end_revision, record.added_revision) ||
                    rigidbody.is_kinematic != record.previous_is_kinematic)
                {
                    record.motion_mark = this->next_mark++;
                }
                record.previous_is_kinematic = rigidbody.is_kinematic;
            }

            // 前と同じ Collider の形は、印を引き継ぐ。切って戻した形と新しい形には、新しい印を付ける。
            bool is_toggled = false;
            for (uint32_t i = 0; i < slot.shape_count; ++i)
            {
                ShapeSource& source = layout.sorted_sources[slot.shape_begin + i];
                const auto found = std::ranges::find_if(record.sources, [&source](const ShapeSource& other) {
                    return other.collider == source.collider && other.type == source.type;
                });
                if (found == record.sources.end())
                {
                    this->MarkSource(source);
                    continue;
                }
                source.mark = found->mark;
                source.marked_revision = found->marked_revision;
                if (source.revision > std::max(this->step_end_revision, found->marked_revision))
                {
                    this->MarkSource(source);
                    is_toggled = true;
                }
            }

            const std::span<const Physics::ShapeDesc> shapes = GetShapes(layout, slot);
            // 切って戻した形のある体は、同じ形でも入れ直す。体と周りを起こして、眠った体でも接触を調べさせるため。
            if (is_toggled || !std::ranges::equal(shapes, record.shapes, IsSameShape))
            {
                const auto result = this->world.SetBodyShapes(record.id, shapes);
                Check(result.has_value(), "MakeShapeDesc が通した形を、PhysicsWorld が断った");
                record.shapes.assign(shapes.begin(), shapes.end());
            }
            else if (!std::ranges::equal(shapes, record.shapes, {}, &Physics::ShapeDesc::surface,
                                         &Physics::ShapeDesc::surface))
            {
                // 形は作り直さない。体の番号と速度を残すため。
                this->surface_buffer.clear();
                for (const Physics::ShapeDesc& shape : shapes)
                {
                    this->surface_buffer.push_back(shape.surface);
                }
                this->world.SetBodySurfaces(record.id, this->surface_buffer);
                record.shapes.assign(shapes.begin(), shapes.end());
            }
            const std::span<const AssetRef> materials =
                std::span<const AssetRef>(layout.sorted_materials).subspan(slot.shape_begin, slot.shape_count);
            record.materials.assign(materials.begin(), materials.end());
            // 検索が外した印も、ここで戻る。
            record.sources.assign(layout.sorted_sources.begin() + slot.shape_begin,
                                  layout.sorted_sources.begin() + slot.shape_begin + slot.shape_count);

            const Physics::BodyPose pose = layout.hierarchy.GetWorldPose(slot.node);
            if (!IsSamePose(pose, record.synced))
            {
                this->world.SetBodyPose(record.id, pose);
                record.synced = pose;
                record.seen = this->world.GetBodyPose(record.id);
            }
        }
    }

    void PhysicsScene::ChangeProperties(BodyRecord& record, const Physics::BodyDesc& desc)
    {
        const bool became_kinematic =
            desc.motion == Physics::BodyMotion::Kinematic && record.desc.motion != Physics::BodyMotion::Kinematic;
        this->world.SetBodyProperties(record.id, desc);
        if (became_kinematic)
        {
            // 残すと、Kinematic の体が、残った速度で動き続ける。
            this->world.SetBodyVelocity(record.id, Physics::BodyVelocity{});
        }
        record.desc = desc;
    }

    void PhysicsScene::ApplyEarlyMotion(BodyLayout& layout, bool is_query)
    {
        if (this->early_motions.empty())
        {
            return;
        }
        const std::span<PhysicsNode> nodes = layout.hierarchy.GetNodes();
        // 表の順ではなく階層の順で回る。同じシーンで同じ結果にするため。
        const auto for_each = [this, &layout, nodes](auto&& function) {
            for (const BodySlot& slot : layout.slots)
            {
                if (!slot.is_rigidbody || slot.record == nullptr)
                {
                    continue;
                }
                const auto found = this->early_motions.find(nodes[slot.node].guid);
                if (found != this->early_motions.end())
                {
                    function(*slot.record, found->second);
                }
            }
        };
        // 体を移すと、周りの体も起きる。眠りが体の順で変わらないように、全部を移してから、最後に眠らせる。
        for_each([this](const BodyRecord& record, EarlyMotion& motion) { this->ApplyEarlyPose(record, motion); });
        for_each([this](const BodyRecord& record, EarlyMotion& motion) { this->ApplyEarlyForces(record, motion); });
        for_each([this](const BodyRecord& record, EarlyMotion& motion) {
            if (motion.is_asleep)
            {
                this->world.SleepBody(record.id);
            }
        });
        if (!is_query)
        {
            this->early_motions.clear();
            return;
        }
        // 検索では、体ができなかった行を次の刻みまで残す。渡した行は消す。残すと、体ができたあとの命令と順が
        // 入れ替わる。
        for (const BodySlot& slot : layout.slots)
        {
            if (slot.is_rigidbody && slot.record != nullptr)
            {
                this->early_motions.erase(nodes[slot.node].guid);
            }
        }
    }

    void PhysicsScene::ApplyEarlyPose(const BodyRecord& record, EarlyMotion& motion)
    {
        SetEarlyKinematic(motion, record.desc.motion == Physics::BodyMotion::Kinematic);
        if (motion.placed_position.has_value() || motion.placed_rotation.has_value())
        {
            const Physics::BodyPose pose = this->world.GetBodyPose(record.id);
            this->world.SetBodyPose(record.id, {motion.placed_position.value_or(pose.position),
                                                motion.placed_rotation.value_or(pose.rotation)});
        }
    }

    void PhysicsScene::ApplyEarlyForces(const BodyRecord& record, const EarlyMotion& motion)
    {
        if (motion.is_kinematic)
        {
            if (motion.target_position.has_value() || motion.target_rotation.has_value())
            {
                this->world.MoveKinematicBody(record.id, motion.target_position, motion.target_rotation);
            }
            return;
        }
        this->world.SetBodyVelocity(
            record.id, {motion.linear_velocity.value_or(Vector3{}), motion.angular_velocity.value_or(Vector3{})});

        Physics::BodyForces forces = motion.forces;
        forces.Add(motion.point_forces);
        // 原点のまわりのモーメントから、重心のまわりのモーメントに直す（-(重心 × 力) = 力 × 重心）。
        const Vector3 center = this->world.GetBodyCenterOfMass(record.id);
        const Physics::ForceTotals& linear = motion.point_forces.linear;
        Physics::BodyForces shift;
        shift.angular = {.force = Physics::ComputeMoment(linear.force, center),
                         .acceleration = Physics::ComputeMoment(linear.acceleration, center),
                         .impulse = Physics::ComputeMoment(linear.impulse, center),
                         .velocity_change = Physics::ComputeMoment(linear.velocity_change, center)};
        forces.Add(shift);
        this->world.AddBodyForces(record.id, forces);
    }

    void PhysicsScene::AddBodies(BodyLayout& layout)
    {
        const std::span<PhysicsNode> nodes = layout.hierarchy.GetNodes();
        for (BodySlot& slot : layout.slots)
        {
            if (slot.record != nullptr)
            {
                continue;
            }
            const PhysicsNode& node = nodes[slot.node];
            Physics::BodyDesc desc;
            if (slot.is_rigidbody)
            {
                desc = MakeBodyDesc(node.entity.Read<Rigidbody>());
            }
            desc.pose = layout.hierarchy.GetWorldPose(slot.node);
            const std::span<const Physics::ShapeDesc> shapes = GetShapes(layout, slot);
            const auto added = this->world.AddBody(desc, shapes);
            if (!added.has_value())
            {
                Check(added.error() == Physics::PhysicsError::BodyLimitExceeded,
                      "MakeShapeDesc が通した形を、PhysicsWorld が断った");
                // 記録を作らずにやめる。残りも足さない。次の刻みに、階層の順でまた足す。
                return;
            }
            BodyRecord record;
            record.id = *added;
            record.is_rigidbody = slot.is_rigidbody;
            record.desc = desc;
            record.synced = desc.pose;
            record.seen = this->world.GetBodyPose(*added);
            record.shapes.assign(shapes.begin(), shapes.end());
            record.materials.assign(layout.sorted_materials.begin() + slot.shape_begin,
                                    layout.sorted_materials.begin() + slot.shape_begin + slot.shape_count);
            record.sources.assign(layout.sorted_sources.begin() + slot.shape_begin,
                                  layout.sorted_sources.begin() + slot.shape_begin + slot.shape_count);
            for (ShapeSource& source : record.sources)
            {
                this->MarkSource(source);
            }
            record.motion_mark = this->next_mark++;
            record.added_revision = TrackedBool::GetLatestRevision();
            record.previous_is_kinematic = slot.is_rigidbody && node.entity.Read<Rigidbody>().is_kinematic;
            record.stamp = this->stamp;
            this->body_entities.insert_or_assign(added->value, node.entity.GetGuid());
            slot.record = &this->records.emplace(node.entity.GetGuid(), std::move(record)).first->second;
        }
    }

    void PhysicsScene::WriteTransforms()
    {
        BodyLayout& layout = this->step_layout;
        const std::span<PhysicsNode> nodes = layout.hierarchy.GetNodes();
        for (uint32_t index = 0; index < nodes.size(); ++index)
        {
            PhysicsNode& node = nodes[index];
            const bool is_parent_dirty = node.parent >= 0 && nodes[static_cast<size_t>(node.parent)].is_dirty;
            const int32_t slot_index = layout.node_slots[index];
            BodyRecord* record = slot_index >= 0 ? layout.slots[static_cast<size_t>(slot_index)].record : nullptr;

            // 書くのは、物理が動かした体と、祖先が書き直された体。後ろは、ワールドの位置を保つために、
            // 新しい親から見た値に直す。Rigidbody の無い Collider の体は、物理で動かないので書かない。
            bool is_written = false;
            if (record != nullptr && record->is_rigidbody)
            {
                const Physics::BodyPose pose = this->world.GetBodyPose(record->id);
                is_written = is_parent_dirty || !IsSamePose(pose, record->seen);
                record->seen = pose;
                if (is_written)
                {
                    layout.hierarchy.WriteLocalPose(index, pose);
                }
            }
            if (!is_written && !is_parent_dirty)
            {
                continue;
            }
            // 次の刻みの走査と同じ計算で求めた姿勢を覚える。次の刻みに違っていれば、スクリプトが動かした。
            layout.hierarchy.UpdatePose(index);
            node.is_dirty = true;
            if (record != nullptr)
            {
                record->synced = layout.hierarchy.GetWorldPose(index);
            }
        }
    }

    void PhysicsScene::RecordStepTransforms()
    {
        BodyLayout& layout = this->step_layout;
        const std::span<PhysicsNode> nodes = layout.hierarchy.GetNodes();
        // 物理が書かなかった体も覚える。覚えないと、足したばかりの体が、毎フレーム「書き換えられた」になる。
        for (const BodySlot& slot : layout.slots)
        {
            if (slot.record != nullptr)
            {
                const Transform& local = nodes[slot.node].local;
                slot.record->step_transform = {local.local_position, local.local_rotation};
                slot.record->written_transform = slot.record->step_transform;
                slot.record->is_released = false;
            }
        }
    }

    bool PhysicsScene::HasAppliedSettings() const
    {
        return this->has_applied_settings;
    }

    uint64_t PhysicsScene::GetQuerySyncCount() const
    {
        return this->query_sync_count;
    }

    QueryBuffers& PhysicsScene::GetQueryBuffers()
    {
        return this->query_buffers;
    }

    std::optional<QueryTarget> PhysicsScene::FindQueryTarget(Scene& scene, Physics::BodyId body,
                                                             uint32_t shape_index) const
    {
        const auto entity = this->body_entities.find(body.value);
        if (entity == this->body_entities.end())
        {
            // キャラクターの体は、エンティティも Collider も、キャラクターのエンティティ。
            const std::optional<Guid> character = this->characters.FindUsableEntity(body);
            if (!character.has_value() || !scene.FindEntity(*character).has_value())
            {
                return std::nullopt;
            }
            return QueryTarget{*character, *character, Physics::ShapeType::Capsule};
        }
        const auto record = this->records.find(entity->second);
        if (record == this->records.end() || shape_index >= record->second.sources.size())
        {
            return std::nullopt;
        }
        const ShapeSource& source = record->second.sources[shape_index];
        // 世界に残した形のうち、消えた Collider と、今は使えない Collider を外す。
        if (!source.is_usable || !scene.FindEntity(source.collider).has_value())
        {
            return std::nullopt;
        }
        return QueryTarget{entity->second, source.collider, source.type};
    }

    const PhysicsScene::ShapeSource* PhysicsScene::FindSource(const Guid& body, bool is_rigidbody, const Guid& collider,
                                                              Physics::ShapeType type) const
    {
        const auto record = this->records.find(body);
        // 動く体と動かない体が入れ替わるときは、体を今の Transform で作り直す。前の行列は使わない。
        if (record == this->records.end() || record->second.is_rigidbody != is_rigidbody)
        {
            return nullptr;
        }
        for (const ShapeSource& source : record->second.sources)
        {
            if (source.collider == collider && source.type == type)
            {
                return &source;
            }
        }
        return nullptr;
    }

    void PhysicsScene::CollectOwnShapes(Scene& scene, const Entity& entity, std::vector<Physics::IgnoredShape>& output)
    {
        const Guid root = entity.GetGuid();
        // 自分と子孫の体。その体の形は、全部が自分か子孫の Collider。
        this->walk_buffer.clear();
        this->walk_buffer.push_back(root);
        for (size_t index = 0; index < this->walk_buffer.size(); ++index)
        {
            const Guid guid = this->walk_buffer[index];
            if (const auto record = this->records.find(guid); record != this->records.end())
            {
                for (uint32_t shape = 0; shape < record->second.sources.size(); ++shape)
                {
                    output.push_back(Physics::IgnoredShape{record->second.id, shape});
                }
            }
            const std::optional<Entity> found = scene.FindEntity(guid);
            if (found.has_value() && found->Has<Children>())
            {
                const std::vector<Guid>& children = found->Read<Children>().children;
                this->walk_buffer.insert(this->walk_buffer.end(), children.begin(), children.end());
            }
        }
        // 自分より上で、いちばん近い Rigidbody の体。親と兄弟の形も入っているので、自分と子孫の形だけを選ぶ。
        const std::span<const Guid> own(this->walk_buffer);
        Entity current = entity;
        while (current.Has<Parent>())
        {
            const Guid parent_guid = current.Read<Parent>().parent;
            const std::optional<Entity> parent = scene.FindEntity(parent_guid);
            if (!parent.has_value())
            {
                break;
            }
            const auto record = this->records.find(parent_guid);
            if (record != this->records.end() && record->second.is_rigidbody)
            {
                for (uint32_t shape = 0; shape < record->second.sources.size(); ++shape)
                {
                    if (std::ranges::find(own, record->second.sources[shape].collider) != own.end())
                    {
                        output.push_back(Physics::IgnoredShape{record->second.id, shape});
                    }
                }
                break;
            }
            current = *parent;
        }
    }

    void PhysicsScene::MarkSource(ShapeSource& source)
    {
        source.mark = this->next_mark++;
        source.marked_revision = TrackedBool::GetLatestRevision();
    }

    void PhysicsScene::EraseRecord(const Guid& entity)
    {
        const auto found = this->records.find(entity);
        if (found == this->records.end())
        {
            return;
        }
        // 補間と書き戻しは、刻み用のスロットから記録を読む。消える記録を指したままにしない。
        for (BodySlot& slot : this->step_layout.slots)
        {
            if (slot.record == &found->second)
            {
                slot.record = nullptr;
            }
        }
        this->world.RemoveBody(found->second.id);
        this->body_entities.erase(found->second.id.value);
        this->records.erase(found);
    }

    void PhysicsScene::SyncForQuery(Scene& scene)
    {
        const uint64_t revision = scene.GetPhysicsRevision();
        if (revision == this->synced_revision)
        {
            return;
        }
        this->synced_revision = revision;
        ++this->query_sync_count;
        // 刻み用の並びは、補間が最後の刻みの値として読む。上書きすると見せる姿勢がずれるので、別の並びを使う。
        BodyLayout& layout = this->query_layout;
        // 使えない値になった Rigidbody の体を、作り直さずに残す。作り直すと、速度が消える。
        layout.hierarchy.Build(scene, this);
        this->CollectBodies(layout, true);
        SortShapes(layout);
        this->MatchQueryBodies(layout);
        this->characters.MarkUnused();
        this->ResolveSurfaces(layout, true);
        this->UpdateQueryBodies(layout);
        this->characters.UpdateBodies(true, this->step_end_revision);
        this->AddBodies(layout);
        this->characters.AddBodies();
        this->ApplyEarlyMotion(layout, true);
        // 次の刻みが消す記録を、指し続けない。
        layout.slots.clear();
        layout.node_slots.clear();
        layout.pending_shapes.clear();
    }

    void PhysicsScene::MatchQueryBodies(BodyLayout& layout)
    {
        const std::span<PhysicsNode> nodes = layout.hierarchy.GetNodes();
        for (BodySlot& slot : layout.slots)
        {
            const Guid& guid = nodes[slot.node].guid;
            const auto found = this->records.find(guid);
            if (found == this->records.end())
            {
                continue;
            }
            if (found->second.is_rigidbody != slot.is_rigidbody)
            {
                // Rigidbody を足したか消した。刻みと同じに、消して足し直す。
                this->EraseRecord(guid);
                continue;
            }
            found->second.is_seen_by_query = true;
            slot.record = &found->second;
        }
        for (const Guid& guid : this->moved_bodies)
        {
            this->EraseRecord(guid);
        }
        this->moved_bodies.clear();
        // 消えた、非アクティブになった、Collider が全部無くなった体は、世界に残す。切って戻したときに、速度を
        // 失わないため。消すのは次の刻み。検索の結果からは、ここで外す。
        for (auto& [guid, record] : this->records)
        {
            if (!record.is_seen_by_query)
            {
                for (ShapeSource& source : record.sources)
                {
                    source.is_usable = false;
                }
            }
            record.is_seen_by_query = false;
        }
    }

    void PhysicsScene::UpdateQueryBodies(BodyLayout& layout)
    {
        for (const BodySlot& slot : layout.slots)
        {
            if (slot.record == nullptr)
            {
                continue;
            }
            BodyRecord& record = *slot.record;
            // 前の形の並びを元にする。今は集まらない Collider（無効、消えた、使えない値）の形は、前のまま世界に
            // 残し、結果からだけ外す。新しい Collider は、後ろに足す。
            this->merged_shapes.assign(record.shapes.begin(), record.shapes.end());
            this->merged_materials.assign(record.materials.begin(), record.materials.end());
            this->merged_sources.assign(record.sources.begin(), record.sources.end());
            for (ShapeSource& source : this->merged_sources)
            {
                source.is_usable = false;
            }
            for (uint32_t i = 0; i < slot.shape_count; ++i)
            {
                const uint32_t sorted_index = slot.shape_begin + i;
                const ShapeSource& source = layout.sorted_sources[sorted_index];
                const auto found = std::ranges::find_if(this->merged_sources, [&source](const ShapeSource& other) {
                    return other.collider == source.collider && other.type == source.type;
                });
                if (found == this->merged_sources.end())
                {
                    this->merged_shapes.push_back(layout.sorted_shapes[sorted_index]);
                    this->merged_materials.push_back(layout.sorted_materials[sorted_index]);
                    this->merged_sources.push_back(source);
                    this->MarkSource(this->merged_sources.back());
                    continue;
                }
                const size_t index = static_cast<size_t>(found - this->merged_sources.begin());
                this->merged_shapes[index] = layout.sorted_shapes[sorted_index];
                this->merged_materials[index] = layout.sorted_materials[sorted_index];
                // 印は変えない。切って戻したかは、次の刻みが決める。
                const ShapeSource previous = *found;
                *found = source;
                found->mark = previous.mark;
                found->marked_revision = previous.marked_revision;
            }

            if (!std::ranges::equal(this->merged_shapes, record.shapes, IsSameShape))
            {
                const auto result = this->world.SetBodyShapes(record.id, this->merged_shapes);
                Check(result.has_value(), "MakeShapeDesc が通した形を、PhysicsWorld が断った");
            }
            else if (!std::ranges::equal(this->merged_shapes, record.shapes, {}, &Physics::ShapeDesc::surface,
                                         &Physics::ShapeDesc::surface))
            {
                this->surface_buffer.clear();
                for (const Physics::ShapeDesc& shape : this->merged_shapes)
                {
                    this->surface_buffer.push_back(shape.surface);
                }
                this->world.SetBodySurfaces(record.id, this->surface_buffer);
            }
            // 質量などの値と姿勢は、次の刻みで合わせる。
            record.shapes.assign(this->merged_shapes.begin(), this->merged_shapes.end());
            record.materials.assign(this->merged_materials.begin(), this->merged_materials.end());
            record.sources.assign(this->merged_sources.begin(), this->merged_sources.end());
        }
    }

    PhysicsScene* PreparePhysicsScene(Scene& scene, const Asset::PhysicsManagerSettings& settings)
    {
        // 世界は大きなメモリを取るので、物理の部品が出てくるまで作らない。
        // 作ったあとは、部品が全部消えた刻みにも、残った体を消すために進める。
        if (scene.GetPhysicsScene() == nullptr && !scene.HasAny<Rigidbody>() && !scene.HasAny<BoxCollider>() &&
            !scene.HasAny<SphereCollider>() && !scene.HasAny<CapsuleCollider>() && !scene.HasAny<MeshCollider>() &&
            !scene.HasAny<CharacterController>())
        {
            return nullptr;
        }
        PhysicsScene& physics = scene.GetOrCreatePhysicsScene();
        physics.ApplySettings(settings);
        return &physics;
    }
}
