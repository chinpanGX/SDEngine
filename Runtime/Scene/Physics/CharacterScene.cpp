#include "pch.h"
#include "Scene/Physics/CharacterScene.h"

#include "Core/Assert.h"
#include "Core/Log.h"
#include "Scene/Hierarchy.h"
#include "Scene/Physics/CharacterController.h"
#include "Scene/Physics/ColliderShape.h"
#include "Scene/Physics/PhysicsScene.h"
#include "Scene/Scene.h"
#include "Scene/Transform.h"
#include "Scene/TransformMath.h"

namespace SDEngine::Scene
{
    namespace
    {
        // 検索、Trigger、Dynamic の体に当たる体の、部品の大きさに対する割合。Unity を測った値。
        constexpr float BODY_SCALE = 0.8f;
        // 親をたどる回数の上限。壊れた階層で止まらないようにする。
        constexpr uint32_t MAX_PARENT_DEPTH = 1024;

        [[nodiscard]] bool IsFinite(const Vector3& value)
        {
            return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
        }

        [[nodiscard]] bool IsFinite(const CharacterController& controller)
        {
            return std::isfinite(controller.slope_limit) && std::isfinite(controller.step_offset) &&
                   std::isfinite(controller.skin_width) && std::isfinite(controller.min_move_distance) &&
                   IsFinite(controller.center) && std::isfinite(controller.radius) && std::isfinite(controller.height);
        }

        [[nodiscard]] bool IsSameBits(const Vector3& a, const Vector3& b)
        {
            // 「同じ入力から同じ計算で出た値か」を見たいので、誤差を許さずにビットで比べる。
            return std::memcmp(&a, &b, sizeof(Vector3)) == 0;
        }

        [[nodiscard]] bool IsSameShape(const Physics::ShapeDesc& a, const Physics::ShapeDesc& b)
        {
            return a.radius == b.radius && a.half_height == b.half_height && a.layer == b.layer;
        }

        [[nodiscard]] DirectX::XMMATRIX MakeLocalMatrix(const Entity& entity)
        {
            if (!entity.Has<Transform>())
            {
                return DirectX::XMMatrixIdentity();
            }
            const Transform& transform = entity.Read<Transform>();
            // TransformSystem と同じ計算にする。
            const DirectX::XMFLOAT4X4 matrix =
                ComposeLocalMatrix(transform.local_scale, transform.local_rotation, transform.local_position);
            return DirectX::XMLoadFloat4x4(&matrix);
        }

        // 今の Transform を親へたどって掛けた、親のワールドの行列。LocalToWorld は前のフレームの値なので使わない。
        [[nodiscard]] DirectX::XMMATRIX MakeParentWorld(Scene& scene, Entity entity)
        {
            DirectX::XMMATRIX world = DirectX::XMMatrixIdentity();
            for (uint32_t depth = 0; depth < MAX_PARENT_DEPTH && entity.Has<Parent>(); ++depth)
            {
                const std::optional<Entity> parent = scene.FindEntity(entity.Read<Parent>().parent);
                if (!parent.has_value())
                {
                    break;
                }
                world = world * MakeLocalMatrix(*parent);
                entity = *parent;
            }
            return world;
        }

        [[nodiscard]] Physics::ShapeDesc MakeBodyShape(const Physics::CharacterDesc& desc)
        {
            Physics::ShapeDesc shape;
            shape.type = Physics::ShapeType::Capsule;
            shape.radius = desc.radius * BODY_SCALE;
            shape.half_height = desc.half_height * BODY_SCALE;
            shape.layer = desc.layer;
            return shape;
        }
    }

    CharacterScene::CharacterScene(Physics::PhysicsWorld& world, uint64_t& next_mark)
        : world(world), next_mark(next_mark)
    {
        this->capsule.direction = CapsuleDirection::YAxis;
        this->ignored_shapes.reserve(HIT_COUNT);
        this->others.reserve(HIT_COUNT);
        this->sided_hits.reserve(HIT_COUNT);
    }

    void CharacterScene::BeginCollect()
    {
        this->entries.clear();
        this->is_limit_reached = false;
        ++this->pass;
    }

    PhysicsProblem CharacterScene::Collect(std::span<const PhysicsNode> nodes, uint32_t index, uint32_t layer)
    {
        const PhysicsNode& node = nodes[index];
        if (!node.entity.Has<CharacterController>())
        {
            return PhysicsProblem::None;
        }
        const CharacterController& controller = node.entity.Read<CharacterController>();
        if (!controller.enabled)
        {
            return PhysicsProblem::None;
        }
        if (!node.is_finite || !IsFinite(controller))
        {
            return PhysicsProblem::NotFinite;
        }
        // 逆行列の無い親の下では、動いたあとの位置を親から見た値に直せない。
        if (node.parent >= 0 && !IsInvertible(nodes[static_cast<size_t>(node.parent)].world))
        {
            return PhysicsProblem::ParentScaleZero;
        }
        this->capsule.center = controller.center;
        this->capsule.radius = controller.radius;
        this->capsule.height = controller.height;
        const auto shape = MakeShapeDesc(this->capsule, node.world);
        if (!shape.has_value() || controller.slope_limit < 0.0f || controller.step_offset < 0.0f ||
            controller.min_move_distance < 0.0f || controller.skin_width <= 0.0f)
        {
            return PhysicsProblem::NotPositive;
        }
        const Physics::CharacterDesc desc{.radius = shape->radius,
                                          .half_height = shape->half_height,
                                          .slope_limit = controller.slope_limit,
                                          .step_offset = controller.step_offset,
                                          .skin_width = controller.skin_width,
                                          .layer = layer};
        // 回転は使わず、いつもワールドの Y に立てる。
        this->entries.push_back(Entry{.guid = node.guid,
                                      .entity = node.entity,
                                      .desc = desc,
                                      .shape = MakeBodyShape(desc),
                                      .center = shape->position,
                                      .revision = std::max(controller.enabled.GetRevision(), node.active_revision)});
        if (const auto found = this->rows.find(node.guid); found != this->rows.end())
        {
            found->second.pass = this->pass;
            found->second.entity = node.entity;
        }
        return PhysicsProblem::None;
    }

    void CharacterScene::RemoveBody(Row& row)
    {
        if (row.body.IsValid())
        {
            this->world.RemoveBody(row.body);
            this->body_entities.erase(row.body.value);
            row.body = {};
        }
    }

    void CharacterScene::MarkShape(Row& row)
    {
        row.shape_mark = this->next_mark++;
        row.marked_revision = TrackedBool::GetLatestRevision();
    }

    void CharacterScene::ClearResult(Row& row)
    {
        row.is_grounded = false;
        row.hits.clear();
    }

    void CharacterScene::RemoveUnused()
    {
        std::erase_if(this->rows, [this](auto& item) {
            Row& row = item.second;
            if (row.pass == this->pass)
            {
                return false;
            }
            this->RemoveBody(row);
            row.is_usable = false;
            return !row.entity.has_value() || !row.entity->IsValid() || !row.entity->Has<CharacterController>();
        });
    }

    void CharacterScene::MarkUnused()
    {
        for (auto& item : this->rows)
        {
            if (item.second.pass != this->pass)
            {
                item.second.is_usable = false;
            }
        }
    }

    void CharacterScene::UpdateBodies(bool is_query, uint64_t step_end_revision)
    {
        for (const Entry& entry : this->entries)
        {
            const auto found = this->rows.find(entry.guid);
            if (found == this->rows.end() || !found->second.body.IsValid())
            {
                continue;
            }
            Row& row = found->second;
            // 合わせが 1 度も無効を見なくても、番号の比べで、切って戻したことが分かる。
            const bool is_toggled = !is_query && entry.revision > std::max(step_end_revision, row.marked_revision);
            // 切って戻したら、同じ形でも入れ直す。眠った体を起こして、接触を調べさせるため。
            if (is_toggled || !IsSameShape(row.shape, entry.shape))
            {
                const auto result = this->world.SetBodyShapes(row.body, std::span(&entry.shape, 1));
                Check(result.has_value(), "MakeShapeDesc が通した形を、PhysicsWorld が断った");
                row.shape = entry.shape;
            }
            if (is_toggled)
            {
                this->MarkShape(row);
            }
            if (!is_query)
            {
                row.center = entry.center;
                if (!IsSameBits(row.body_center, row.center))
                {
                    this->world.SetBodyPose(row.body, Physics::BodyPose{row.center, Quaternion{}});
                    row.body_center = row.center;
                }
            }
            row.mover->SetDesc(entry.desc);
            row.is_usable = true;
        }
    }

    void CharacterScene::AddBodies()
    {
        for (const Entry& entry : this->entries)
        {
            const auto [item, is_new] = this->rows.try_emplace(entry.guid);
            Row& row = item->second;
            if (is_new)
            {
                row.mover = std::make_unique<Physics::CharacterMover>(this->world);
                row.hits.reserve(HIT_COUNT);
            }
            row.entity = entry.entity;
            row.pass = this->pass;
            if (row.body.IsValid())
            {
                continue;
            }
            row.mover->SetDesc(entry.desc);
            if (this->is_limit_reached)
            {
                continue;
            }
            Physics::BodyDesc body;
            body.motion = Physics::BodyMotion::Kinematic;
            body.pose.position = entry.center;
            body.use_gravity = false;
            const auto added = this->world.AddBody(body, std::span(&entry.shape, 1));
            if (!added.has_value())
            {
                // エラーは、世界が 1 回出す。
                Check(added.error() == Physics::PhysicsError::BodyLimitExceeded,
                      "MakeShapeDesc が通した形を、PhysicsWorld が断った");
                this->is_limit_reached = true;
                continue;
            }
            row.body = *added;
            this->body_entities[row.body.value] = entry.guid;
            row.shape = entry.shape;
            row.center = entry.center;
            row.body_center = entry.center;
            row.is_usable = true;
            this->MarkShape(row);
        }
    }

    void CharacterScene::RemoveDestroyed(Scene& scene)
    {
        std::erase_if(this->rows, [this, &scene](auto& item) {
            if (scene.FindEntity(item.first).has_value())
            {
                return false;
            }
            this->RemoveBody(item.second);
            return true;
        });
        std::erase_if(this->entries,
                      [&scene](const Entry& entry) { return !scene.FindEntity(entry.guid).has_value(); });
    }

    std::optional<Guid> CharacterScene::FindUsableEntity(Physics::BodyId body) const
    {
        const auto entity = this->body_entities.find(body.value);
        if (entity == this->body_entities.end())
        {
            return std::nullopt;
        }
        const auto row = this->rows.find(entity->second);
        if (row == this->rows.end() || !row->second.is_usable)
        {
            return std::nullopt;
        }
        return entity->second;
    }

    std::optional<ContactSide> CharacterScene::FindContactSide(Physics::BodyId body) const
    {
        const auto entity = this->body_entities.find(body.value);
        return entity != this->body_entities.end() ? this->FindContactSide(entity->second) : std::nullopt;
    }

    std::optional<ContactSide> CharacterScene::FindContactSide(const Guid& entity) const
    {
        const auto row = this->rows.find(entity);
        if (row == this->rows.end() || !row->second.body.IsValid())
        {
            return std::nullopt;
        }
        return ContactSide{.entity = entity,
                           .collider = entity,
                           .type = Physics::ShapeType::Capsule,
                           .is_character = true,
                           .shape_mark = row->second.shape_mark};
    }

    CharacterScene::MoveTarget CharacterScene::FindMoveTarget(Scene& scene, const Entity& entity, Row*& row)
    {
        const auto found = this->rows.find(entity.GetGuid());
        row = found != this->rows.end() ? &found->second : nullptr;
        if (!entity.Read<CharacterController>().enabled || !IsActiveInHierarchy(scene, entity))
        {
            return MoveTarget::Paused;
        }
        if (row == nullptr || !row->body.IsValid() || !row->is_usable)
        {
            return MoveTarget::Blocked;
        }
        return MoveTarget::Ready;
    }

    CollisionSides CharacterScene::MoveRow(Scene& scene, PhysicsScene& physics, const Entity& entity, Row& row,
                                           const Vector3& motion)
    {
        ClearResult(row);
        const CharacterController& controller = entity.Read<CharacterController>();
        const double length =
            std::sqrt(static_cast<double>(motion.x) * motion.x + static_cast<double>(motion.y) * motion.y +
                      static_cast<double>(motion.z) * motion.z);
        if (!(length > 0.0) || length < static_cast<double>(controller.min_move_distance) || !entity.Has<Transform>())
        {
            return {};
        }
        const DirectX::XMMATRIX parent_world = MakeParentWorld(scene, entity);
        DirectX::XMFLOAT4X4 stored_parent;
        DirectX::XMStoreFloat4x4(&stored_parent, parent_world);
        // 警告は、次の刻みが 1 回出す。
        if (!IsInvertible(stored_parent))
        {
            return {};
        }

        const Guid guid = entity.GetGuid();
        this->ignored_shapes.clear();
        physics.CollectOwnShapes(scene, entity, this->ignored_shapes);
        // 体は前の刻みの位置にあるので、キャラクターどうしは体では当てない。使わない部品の残した体も、
        // 見えない壁にしない。
        for (const auto& item : this->rows)
        {
            if (item.second.body.IsValid())
            {
                this->ignored_shapes.push_back(Physics::IgnoredShape{item.second.body, 0});
            }
        }
        this->others.clear();
        for (const Entry& entry : this->entries)
        {
            const auto found = this->rows.find(entry.guid);
            if (entry.guid == guid || found == this->rows.end() || !found->second.body.IsValid() ||
                !found->second.is_usable)
            {
                continue;
            }
            this->others.push_back(
                Physics::OtherCharacter{found->second.mover.get(), found->second.body, found->second.center});
        }

        row.center = row.mover->Move(row.center, motion, this->ignored_shapes, this->others);

        // 中心から、今の回転と拡大を掛けた Center を引いて、エンティティの位置にする。回転と拡大は変えない。
        Transform& transform = entity.Get<Transform>();
        const DirectX::XMMATRIX entity_world = MakeLocalMatrix(entity) * parent_world;
        const DirectX::XMVECTOR offset = DirectX::XMVector3TransformNormal(
            DirectX::XMVectorSet(controller.center.x, controller.center.y, controller.center.z, 0.0f), entity_world);
        const DirectX::XMVECTOR position =
            DirectX::XMVectorSubtract(DirectX::XMVectorSet(row.center.x, row.center.y, row.center.z, 1.0f), offset);
        const DirectX::XMVECTOR local =
            DirectX::XMVector3TransformCoord(position, DirectX::XMMatrixInverse(nullptr, parent_world));
        transform.local_position = {DirectX::XMVectorGetX(local), DirectX::XMVectorGetY(local),
                                    DirectX::XMVectorGetZ(local)};

        // Collider と当たった所の組ごとに、最初に当たった 1 件だけを残す。
        CollisionSides sides;
        this->sided_hits.clear();
        for (const Physics::CharacterContact& contact : row.mover->GetContacts())
        {
            sides.sides |= contact.side == Physics::CharacterContactSide::Sides;
            sides.above |= contact.side == Physics::CharacterContactSide::Above;
            sides.below |= contact.side == Physics::CharacterContactSide::Below;
            const std::optional<QueryTarget> target = physics.FindQueryTarget(scene, contact.body, contact.shape_index);
            if (!target.has_value())
            {
                continue;
            }
            const bool is_listed = std::ranges::any_of(this->sided_hits, [&](const SidedHit& other) {
                return other.hit.entity == target->entity && other.hit.collider == target->collider &&
                       other.side == contact.side;
            });
            if (!is_listed && this->sided_hits.size() < HIT_COUNT)
            {
                this->sided_hits.push_back(SidedHit{
                    CharacterHit{target->entity, target->collider, contact.point, contact.normal}, contact.side});
            }
        }
        std::sort(this->sided_hits.begin(), this->sided_hits.end(), [](const SidedHit& a, const SidedHit& b) {
            return std::tie(a.hit.entity, a.hit.collider, a.side) < std::tie(b.hit.entity, b.hit.collider, b.side);
        });
        for (const SidedHit& sided : this->sided_hits)
        {
            row.hits.push_back(sided.hit);
        }
        row.is_grounded = sides.below;
        return sides;
    }

    CollisionSides CharacterScene::Move(Scene& scene, PhysicsScene& physics, const Entity& entity,
                                        const Vector3& motion)
    {
        Row* row = nullptr;
        const MoveTarget target = this->FindMoveTarget(scene, entity, row);
        if (target != MoveTarget::Ready)
        {
            if (target == MoveTarget::Blocked && row != nullptr)
            {
                ClearResult(*row);
            }
            return {};
        }
        if (!IsFinite(motion))
        {
            if (physics.MarkWarning(RigidbodyWarning::InvalidCharacterMotion))
            {
                LogWarning("Physics", "CharacterControl: 数でない値か無限大を渡した。何もしない。");
            }
            ClearResult(*row);
            return {};
        }
        return this->MoveRow(scene, physics, entity, *row, motion);
    }

    bool CharacterScene::SimpleMove(Scene& scene, PhysicsScene& physics, const Entity& entity, const Vector3& speed)
    {
        Row* row = nullptr;
        const MoveTarget target = this->FindMoveTarget(scene, entity, row);
        if (target != MoveTarget::Ready)
        {
            if (target == MoveTarget::Blocked && row != nullptr)
            {
                ClearResult(*row);
            }
            return false;
        }
        // 使えない速さを横の速さに入れると、床に触れるまで新しい速さを使わない決まりのために、二度と動けなくなる。
        // 空中で speed を使わないときも断る。y は使わないので調べない。
        if (!std::isfinite(speed.x) || !std::isfinite(speed.z))
        {
            if (physics.MarkWarning(RigidbodyWarning::InvalidCharacterMotion))
            {
                LogWarning("Physics", "CharacterControl: 数でない値か無限大を渡した。何もしない。");
            }
            ClearResult(*row);
            return false;
        }
        const float delta_seconds = scene.GetStageDeltaSeconds();
        if (!(delta_seconds > 0.0f))
        {
            ClearResult(*row);
            return false;
        }
        // 空中では向きを変えられない。
        if (row->is_grounded)
        {
            row->horizontal_speed = {speed.x, 0.0f, speed.z};
        }
        row->vertical_speed += scene.GetGravity().y * delta_seconds;
        const Vector3 motion{row->horizontal_speed.x * delta_seconds, row->vertical_speed * delta_seconds,
                             row->horizontal_speed.z * delta_seconds};
        static_cast<void>(this->MoveRow(scene, physics, entity, *row, motion));
        // 短すぎて動かなかったときは、縦の速さを残す。捨てると、短い刻みでは床が消えても落ちない。
        if (row->is_grounded)
        {
            row->vertical_speed = 0.0f;
        }
        return row->is_grounded;
    }

    bool CharacterScene::IsGrounded(const Guid& entity) const
    {
        const auto row = this->rows.find(entity);
        return row != this->rows.end() && row->second.is_grounded;
    }

    std::span<const CharacterHit> CharacterScene::GetHits(Scene& scene, const Entity& entity) const
    {
        const auto row = this->rows.find(entity.GetGuid());
        if (row == this->rows.end() || !entity.Read<CharacterController>().enabled ||
            !IsActiveInHierarchy(scene, entity))
        {
            return {};
        }
        return row->second.hits;
    }
}
