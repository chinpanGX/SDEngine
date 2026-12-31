#include "pch.h"
#include "Scene/Physics/PhysicsScene.h"

#include "Core/Log.h"
#include "Scene/EntityInfo.h"
#include "Scene/FixedStepClock.h"
#include "Scene/Hierarchy.h"
#include "Scene/Physics/BoxCollider.h"
#include "Scene/Physics/CapsuleCollider.h"
#include "Scene/Physics/ColliderShape.h"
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
        constexpr std::array<std::string_view, 4> COMPONENT_NAMES{"Rigidbody", "BoxCollider", "SphereCollider",
                                                                  "CapsuleCollider"};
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
            if (a.type != b.type || a.layer != b.layer)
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

    PhysicsScene::PhysicsScene() : world(Physics::PhysicsWorldDesc{})
    {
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

    void PhysicsScene::Step(Scene& scene, const Asset::PhysicsManagerSettings& settings, float delta_seconds)
    {
        this->ApplySettings(settings);
        ++this->stamp;
        this->hierarchy.Build(scene);
        this->CollectBodies();
        this->SortShapes();
        // 消す、変える、足すの順にする。体の上限に空きを作ってから足す。足す順は階層だけで決まり、同じシーンで
        // 同じ結果になる。
        this->RemoveStaleBodies();
        this->ResolveSurfaces();
        this->UpdateBodies();
        this->AddBodies();
        this->ApplyEarlyMotion();
        for (const BodySlot& slot : this->slots)
        {
            if (slot.record != nullptr)
            {
                slot.record->previous_pose = this->world.GetBodyPose(slot.record->id);
            }
        }
        this->world.Step(delta_seconds);
        this->WriteTransforms();
        this->RecordStepTransforms();
    }

    void PhysicsScene::WriteDisplayPoses(const FixedStepClock& clock)
    {
        const std::span<PhysicsNode> nodes = this->hierarchy.GetNodes();
        // 補間を切った直後は、書いた値を最後の刻みの値に戻すために、もう 1 回だけ通す。
        const bool has_work = std::ranges::any_of(this->slots, [nodes](const BodySlot& slot) {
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
            this->hierarchy.ResetDisplayPose(index);
            const PhysicsNode& node = nodes[index];
            if (!node.entity.IsValid())
            {
                continue;
            }
            const int32_t slot_index = this->node_slots[index];
            BodyRecord* record = nullptr;
            if (slot_index >= 0 && this->slots[static_cast<size_t>(slot_index)].is_rigidbody &&
                node.entity.Has<Transform>())
            {
                record = this->slots[static_cast<size_t>(slot_index)].record;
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
                    this->hierarchy.SetDisplayPose(index, {node.local.local_position, node.local.local_rotation});
                }
                continue;
            }
            Physics::BodyPose local_pose = record->step_transform;
            if (is_displaced)
            {
                // 親は今の Transform ではなく見せる姿勢で見る。スクリプトが親を動かしたときに、子が付いて動くように。
                local_pose = this->hierarchy.ToDisplayLocalPose(index, display_pose.value_or(record->seen));
                this->hierarchy.SetDisplayPose(index, local_pose);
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
        const std::span<PhysicsNode> nodes = this->hierarchy.GetNodes();
        for (const BodySlot& slot : this->slots)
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
        const std::span<PhysicsNode> nodes = this->hierarchy.GetNodes();
        // スロットは記録を指すので、記録を消す前に外す。外したスロットは、補間と書き戻しが飛ばす。
        for (BodySlot& slot : this->slots)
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
            return true;
        });
        std::erase_if(this->reports, [&scene](const auto& item) { return !scene.FindEntity(item.first).has_value(); });
        std::erase_if(this->early_motions,
                      [&scene](const auto& item) { return !scene.FindEntity(item.first).has_value(); });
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
    void PhysicsScene::CollectCollider(uint32_t node_index, uint8_t bit, uint8_t& problems, PhysicsProblem& reason)
    {
        const PhysicsNode& node = this->hierarchy.GetNodes()[node_index];
        if (!node.entity.Has<Collider>())
        {
            return;
        }
        const Collider& collider = node.entity.Read<Collider>();
        if (!collider.enabled || collider.is_trigger)
        {
            return;
        }
        if (!node.is_finite)
        {
            problems = static_cast<uint8_t>(problems | (1u << bit));
            reason = PhysicsProblem::NotFinite;
            return;
        }
        int32_t slot_index = this->node_slots[node.owner >= 0 ? static_cast<size_t>(node.owner) : node_index];
        const DirectX::XMFLOAT4X4 body_scale =
            slot_index >= 0 ? this->slots[static_cast<size_t>(slot_index)].body_scale : MakeBodyScale(node);
        // 行ベクトルの決まりなので、子の側の行列を左に置く。
        const auto shape = MakeShapeDesc(collider, MultiplyMatrices(node.chain, body_scale));
        if (!shape.has_value())
        {
            problems = static_cast<uint8_t>(problems | (1u << bit));
            reason =
                shape.error() == ColliderProblem::NotFinite ? PhysicsProblem::NotFinite : PhysicsProblem::NotPositive;
            return;
        }
        if (slot_index < 0)
        {
            // 使える Rigidbody が自分にも祖先にも無い Collider は、エンティティごとに動かない体になる。
            slot_index = static_cast<int32_t>(this->slots.size());
            this->node_slots[node_index] = slot_index;
            this->slots.push_back(BodySlot{.node = node_index, .is_rigidbody = false, .body_scale = body_scale});
        }
        PendingShape pending{.slot = static_cast<uint32_t>(slot_index), .shape = *shape, .material = collider.material};
        pending.shape.layer = GetLayer(node.entity);
        this->pending_shapes.push_back(pending);
    }

    void PhysicsScene::CollectBodies()
    {
        const std::span<PhysicsNode> nodes = this->hierarchy.GetNodes();
        this->slots.clear();
        this->pending_shapes.clear();
        this->node_slots.assign(nodes.size(), -1);
        size_t seen_reports = 0;
        for (uint32_t index = 0; index < nodes.size(); ++index)
        {
            const PhysicsNode& node = nodes[index];
            if (!node.is_active)
            {
                continue;
            }
            uint8_t problems = 0;
            std::array<PhysicsProblem, 4> reasons{};
            if (node.has_rigidbody)
            {
                this->node_slots[index] = static_cast<int32_t>(this->slots.size());
                this->slots.push_back(BodySlot{.node = index, .is_rigidbody = true, .body_scale = MakeBodyScale(node)});
            }
            else if (node.rigidbody_problem != PhysicsProblem::None)
            {
                problems = static_cast<uint8_t>(1u << RIGIDBODY_BIT);
                reasons[RIGIDBODY_BIT] = node.rigidbody_problem;
            }
            this->CollectCollider<BoxCollider>(index, BOX_BIT, problems, reasons[BOX_BIT]);
            this->CollectCollider<SphereCollider>(index, SPHERE_BIT, problems, reasons[SPHERE_BIT]);
            this->CollectCollider<CapsuleCollider>(index, CAPSULE_BIT, problems, reasons[CAPSULE_BIT]);
            if (problems != 0 || !this->reports.empty())
            {
                this->UpdateReports(node, problems, reasons);
                seen_reports += problems != 0 ? 1u : 0u;
            }
        }
        // 消えたエンティティと、非アクティブになったエンティティの印を捨てる。戻ったときに、もう一度出すため。
        if (seen_reports != this->reports.size())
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

    void PhysicsScene::SortShapes()
    {
        // 階層の順に集めた形を、体ごとにまとめ直す。体の中の順は、階層の順のまま。
        this->shape_cursors.assign(this->slots.size(), 0);
        for (const PendingShape& pending : this->pending_shapes)
        {
            ++this->slots[pending.slot].shape_count;
        }
        uint32_t begin = 0;
        for (size_t index = 0; index < this->slots.size(); ++index)
        {
            this->slots[index].shape_begin = begin;
            this->shape_cursors[index] = begin;
            begin += this->slots[index].shape_count;
        }
        this->sorted_shapes.resize(this->pending_shapes.size());
        this->sorted_materials.resize(this->pending_shapes.size());
        for (const PendingShape& pending : this->pending_shapes)
        {
            const uint32_t index = this->shape_cursors[pending.slot]++;
            this->sorted_shapes[index] = pending.shape;
            this->sorted_materials[index] = pending.material;
        }
    }

    void PhysicsScene::ResolveSurfaces()
    {
        IPhysicsMaterialProvider* const provider = GetPhysicsMaterialProvider();
        // 実体の版は 1 から始まるので、入口があとからできても、版の違いで見つかる。
        const uint64_t revision = provider != nullptr ? provider->GetRevision() : 0;
        const bool is_revision_changed = revision != this->material_revision;
        this->material_revision = revision;
        for (const BodySlot& slot : this->slots)
        {
            for (uint32_t i = 0; i < slot.shape_count; ++i)
            {
                const AssetRef& material = this->sorted_materials[slot.shape_begin + i];
                Physics::ShapeDesc& shape = this->sorted_shapes[slot.shape_begin + i];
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

    std::span<const Physics::ShapeDesc> PhysicsScene::GetShapes(const BodySlot& slot) const
    {
        return std::span<const Physics::ShapeDesc>(this->sorted_shapes).subspan(slot.shape_begin, slot.shape_count);
    }

    void PhysicsScene::RemoveStaleBodies()
    {
        const std::span<PhysicsNode> nodes = this->hierarchy.GetNodes();
        size_t kept = 0;
        for (BodySlot& slot : this->slots)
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
                it = this->records.erase(it);
            }
            else
            {
                ++it;
            }
        }
    }

    void PhysicsScene::UpdateBodies()
    {
        const std::span<PhysicsNode> nodes = this->hierarchy.GetNodes();
        for (const BodySlot& slot : this->slots)
        {
            if (slot.record == nullptr)
            {
                continue;
            }
            BodyRecord& record = *slot.record;
            if (slot.is_rigidbody)
            {
                const Physics::BodyDesc desc = MakeBodyDesc(nodes[slot.node].entity.Read<Rigidbody>());
                if (!IsSameProperties(desc, record.desc))
                {
                    this->ChangeProperties(record, desc);
                }
            }

            const std::span<const Physics::ShapeDesc> shapes = this->GetShapes(slot);
            if (!std::ranges::equal(shapes, record.shapes, IsSameShape))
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
                std::span<const AssetRef>(this->sorted_materials).subspan(slot.shape_begin, slot.shape_count);
            record.materials.assign(materials.begin(), materials.end());

            const Physics::BodyPose pose = this->hierarchy.GetWorldPose(slot.node);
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

    void PhysicsScene::ApplyEarlyMotion()
    {
        if (this->early_motions.empty())
        {
            return;
        }
        const std::span<PhysicsNode> nodes = this->hierarchy.GetNodes();
        // 表の順ではなく階層の順で回る。同じシーンで同じ結果にするため。
        const auto for_each = [this, nodes](auto&& function) {
            for (const BodySlot& slot : this->slots)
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
        this->early_motions.clear();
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

    void PhysicsScene::AddBodies()
    {
        const std::span<PhysicsNode> nodes = this->hierarchy.GetNodes();
        for (BodySlot& slot : this->slots)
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
            desc.pose = this->hierarchy.GetWorldPose(slot.node);
            const std::span<const Physics::ShapeDesc> shapes = this->GetShapes(slot);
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
            record.materials.assign(this->sorted_materials.begin() + slot.shape_begin,
                                    this->sorted_materials.begin() + slot.shape_begin + slot.shape_count);
            record.stamp = this->stamp;
            slot.record = &this->records.emplace(node.entity.GetGuid(), std::move(record)).first->second;
        }
    }

    void PhysicsScene::WriteTransforms()
    {
        const std::span<PhysicsNode> nodes = this->hierarchy.GetNodes();
        for (uint32_t index = 0; index < nodes.size(); ++index)
        {
            PhysicsNode& node = nodes[index];
            const bool is_parent_dirty = node.parent >= 0 && nodes[static_cast<size_t>(node.parent)].is_dirty;
            const int32_t slot_index = this->node_slots[index];
            BodyRecord* record = slot_index >= 0 ? this->slots[static_cast<size_t>(slot_index)].record : nullptr;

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
                    this->hierarchy.WriteLocalPose(index, pose);
                }
            }
            if (!is_written && !is_parent_dirty)
            {
                continue;
            }
            // 次の刻みの走査と同じ計算で求めた姿勢を覚える。次の刻みに違っていれば、スクリプトが動かした。
            this->hierarchy.UpdatePose(index);
            node.is_dirty = true;
            if (record != nullptr)
            {
                record->synced = this->hierarchy.GetWorldPose(index);
            }
        }
    }

    void PhysicsScene::RecordStepTransforms()
    {
        const std::span<PhysicsNode> nodes = this->hierarchy.GetNodes();
        // 物理が書かなかった体も覚える。覚えないと、足したばかりの体が、毎フレーム「書き換えられた」になる。
        for (const BodySlot& slot : this->slots)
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
}
