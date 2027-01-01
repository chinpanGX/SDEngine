#include "pch.h"

#include "Physics/PhysicsWorld.h"

#include <algorithm>

#include "Core/Assert.h"
#include "Core/Log.h"

#pragma warning(push, 0)
#include <Jolt/Jolt.h>

#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Geometry/AABox.h>
#include <Jolt/Physics/Body/Body.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Body/BodyLockInterface.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/Shape/Shape.h>
#include <Jolt/Physics/Collision/SimShapeFilter.h>
#include <Jolt/Physics/EPhysicsUpdateError.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#pragma warning(pop)

#include "Physics/PhysicsWorldImpl.h"
#include "Physics/SurfaceContactListener.h"

namespace SDEngine::Physics
{
    namespace
    {
        // これより遅い衝突は跳ね返らない。メートル毎秒。
        constexpr float MIN_VELOCITY_FOR_RESTITUTION = 2.0f;
        // 止まった体に残るめり込みの上限。メートル。Jolt の既定（0.02）だと、落ちて止まった箱がちょうど 0.02 沈んだ
        // まま残り、置いた高さとの差が 0.02 に収まらない。
        constexpr float PENETRATION_SLOP = 0.01f;
        // 周りを起こす箱を広げる長さ。Jolt が接触とみなす距離（めり込みの許容と、先読みの距離の和）より大きくする。
        constexpr float WAKE_MARGIN = 0.05f;
        // 動かした Kinematic の体を起きているとみなす刻みの数。着いた刻みのあとと、その次の刻みのあとまで起きている。
        constexpr uint8_t KINEMATIC_AWAKE_STEPS = 3;

        void CheckProperties(const BodyDesc& desc)
        {
            Check(std::isfinite(desc.mass) && desc.mass > 0.0f, "the mass of a physics body must be greater than 0");
            Check(std::isfinite(desc.linear_damping) && desc.linear_damping >= 0.0f &&
                      std::isfinite(desc.angular_damping) && desc.angular_damping >= 0.0f,
                  "the damping of a physics body must not be negative");
        }

        void CheckSurface(const SurfaceMaterial& surface)
        {
            Check(std::isfinite(surface.dynamic_friction) && surface.dynamic_friction >= 0.0f &&
                      std::isfinite(surface.static_friction) && surface.static_friction >= 0.0f,
                  "the friction of a physics surface must not be negative");
            Check(std::isfinite(surface.bounciness) && surface.bounciness >= 0.0f && surface.bounciness <= 1.0f,
                  "the bounciness of a physics surface must be 0 to 1");
            // 外の値は、優先の表の外を読む。
            Check(surface.friction_combine <= CombineMode::Maximum && surface.bounce_combine <= CombineMode::Maximum,
                  "the combine mode of a physics surface must be 0 to 3");
        }

        void CheckSurfaces(std::span<const ShapeDesc> shapes)
        {
            for (const ShapeDesc& shape : shapes)
            {
                CheckSurface(shape.surface);
            }
        }

        void CopySurfaces(std::span<const ShapeDesc> shapes, std::vector<SurfaceMaterial>& surfaces)
        {
            surfaces.clear();
            for (const ShapeDesc& shape : shapes)
            {
                surfaces.push_back(shape.surface);
            }
        }

        void CopyShapeData(std::span<const ShapeDesc> shapes, std::vector<JPH::uint64>& shape_data)
        {
            shape_data.clear();
            for (size_t i = 0; i < shapes.size(); ++i)
            {
                shape_data.push_back(MakeShapeData(shapes[i], i));
            }
        }

        // Jolt は、同じ体の組で法線の近い接触を 1 つの面にまとめる。まとめた面は、最初に当たった形しか覚えない。
        // 接触する形が 2 つ以上ある体でまとめると、どの形が触れたかと、形ごとの表面の値が分からなくなる。
        // そういう体だけ、まとめない。Trigger は接触を作らないので数えない。
        [[nodiscard]] bool CanReduceManifolds(std::span<const ShapeDesc> shapes)
        {
            return std::ranges::count(shapes, false, &ShapeDesc::is_trigger) <= 1;
        }

        [[nodiscard]] bool HasTrigger(std::span<const ShapeDesc> shapes)
        {
            return std::ranges::any_of(shapes, &ShapeDesc::is_trigger);
        }

        // pose のほかの値が同じか。
        [[nodiscard]] bool HasSameProperties(const BodyDesc& a, const BodyDesc& b)
        {
            return a.motion == b.motion && a.mass == b.mass && a.linear_damping == b.linear_damping &&
                   a.angular_damping == b.angular_damping && a.use_gravity == b.use_gravity &&
                   a.is_continuous == b.is_continuous && a.freeze_position == b.freeze_position &&
                   a.freeze_rotation == b.freeze_rotation;
        }
    }

    PhysicsWorld::Impl::Impl(const PhysicsWorldDesc& desc)
        : temp_allocator(std::make_unique<JPH::TempAllocatorImplWithMallocFallback>(desc.temp_memory_bytes)),
          job_system(std::make_unique<JPH::JobSystemSingleThreaded>(JPH::cMaxPhysicsJobs)),
          object_pair_filter(this->matrix), shape_pair_filter(this->matrix, this->shape_data),
          contact_collector(desc.max_contacts, this->shape_data),
          physics_system(std::make_unique<JPH::PhysicsSystem>()), max_bodies(desc.max_bodies)
    {
        this->matrix.fill(0xffffffffu);
        this->records.resize(desc.max_bodies);
        this->active_records.reserve(desc.max_bodies);
        this->wake_hits.reserve(desc.max_bodies);
        this->surfaces.resize(desc.max_bodies);
        this->shape_data.resize(desc.max_bodies);
        this->contact_listener =
            std::make_unique<SurfaceContactListener>(this->surfaces, this->shape_data, this->contact_collector);
        // 広い範囲の木を作り直す刻みで、Jolt は体の数に比例する配列を 2 つ取る。大きいほうは、体 1 つにつき Vec3 が
        // 1 つ。体の上限の分を先に取っておき、木を初めて作り直す刻みでも確保しないようにする。
        this->step_cache.Reserve(uint64_t{desc.max_bodies} * sizeof(JPH::Vec3));
        // ジョブの置き場は、初めてジョブを作るときに確保される。ここで 1
        // つ作って放し、最初の刻みで確保しないようにする。
        static_cast<void>(this->job_system->CreateJob("Warm", JPH::Color::sWhite, [] {}, 0));
        // 作ったスレッドだけで使うので、体のロックは既定の数にする。
        this->physics_system->Init(desc.max_bodies, 0, desc.max_body_pairs, desc.max_contacts, this->broad_phase_layers,
                                   this->object_versus_broad_phase_filter, this->object_pair_filter);
        this->physics_system->SetSimShapeFilter(&this->shape_pair_filter);
        this->physics_system->SetContactListener(this->contact_listener.get());
        this->physics_system->SetGravity(ToJolt(desc.gravity));
        JPH::PhysicsSettings settings = this->physics_system->GetPhysicsSettings();
        settings.mMinVelocityForRestitution = MIN_VELOCITY_FOR_RESTITUTION;
        settings.mPenetrationSlop = PENETRATION_SLOP;
        this->physics_system->SetPhysicsSettings(settings);
    }

    PhysicsWorld::Impl::~Impl() = default;

    JPH::BodyID PhysicsWorld::Impl::Resolve(BodyId body) const
    {
        const JPH::BodyID id(body.value);
        const uint32_t index = id.GetIndex();
        Check(body.IsValid() && index < this->records.size() && this->records[index].id == body.value,
              "the physics body id is not valid");
        return id;
    }

    JPH::Body& PhysicsWorld::Impl::GetBody(const JPH::BodyID& id) const
    {
        return *this->physics_system->GetBodyLockInterfaceNoLock().TryGetBody(id);
    }

    void PhysicsWorld::Impl::WakeAround(JPH::AABox box)
    {
        // 見つけた体は、検索が終わってから起こす。検索のあいだは、広域の木を読んでいるため。
        class Collector final : public JPH::CollideShapeBodyCollector
        {
          public:
            explicit Collector(std::vector<JPH::BodyID>& hits) : hits(hits)
            {
            }

            void AddHit(const JPH::BodyID& body) override
            {
                // 並びは体の数の上限まで取ってあるので、伸びない。
                if (this->hits.size() < this->hits.capacity())
                {
                    this->hits.push_back(body);
                }
            }

          private:
            std::vector<JPH::BodyID>& hits;
        };
        box.ExpandBy(JPH::Vec3::sReplicate(WAKE_MARGIN));
        this->wake_hits.clear();
        Collector collector(this->wake_hits);
        this->physics_system->GetBroadPhaseQuery().CollideAABox(box, collector, JPH::BroadPhaseLayerFilter(),
                                                                JPH::ObjectLayerFilter());
        this->physics_system->GetBodyInterfaceNoLock().ActivateBodies(this->wake_hits.data(),
                                                                      static_cast<int>(this->wake_hits.size()));
    }

    void PhysicsWorld::Impl::WakeAllMoving()
    {
        JPH::BodyInterface& body_interface = this->physics_system->GetBodyInterfaceNoLock();
        for (const BodyRecord& record : this->records)
        {
            if (record.id == 0xffffffffu)
            {
                continue;
            }
            const JPH::BodyID id(record.id);
            if (!this->GetBody(id).IsStatic())
            {
                body_interface.ActivateBody(id);
            }
        }
    }

    PhysicsError PhysicsWorld::Impl::ReportBodyLimit()
    {
        if (!this->is_body_limit_reported)
        {
            this->is_body_limit_reported = true;
            LogError("Physics", "The number of physics bodies reached the limit. The body was not added.");
        }
        return PhysicsError::BodyLimitExceeded;
    }

    void PhysicsWorld::Impl::ReportStepErrors(JPH::EPhysicsUpdateError errors)
    {
        const uint32_t new_errors = static_cast<uint32_t>(errors) & ~this->reported_step_errors;
        if (new_errors == 0)
        {
            return;
        }
        this->reported_step_errors |= new_errors;
        if ((new_errors & static_cast<uint32_t>(JPH::EPhysicsUpdateError::ManifoldCacheFull)) != 0)
        {
            LogError("Physics", "The number of contacts reached the limit. Some contacts were ignored.");
        }
        if ((new_errors & static_cast<uint32_t>(JPH::EPhysicsUpdateError::BodyPairCacheFull)) != 0)
        {
            LogError("Physics", "The number of body pairs reached the limit. Some contacts were ignored.");
        }
        if ((new_errors & static_cast<uint32_t>(JPH::EPhysicsUpdateError::ContactConstraintsFull)) != 0)
        {
            LogError("Physics", "The number of contact constraints reached the limit. Some contacts were ignored.");
        }
    }

    PhysicsWorld::PhysicsWorld(const PhysicsWorldDesc& desc)
    {
        Check(IsFinite(desc.gravity), "the gravity must be finite");
        InitializeJolt();
        this->impl = std::make_unique<Impl>(desc);
    }

    PhysicsWorld::~PhysicsWorld() = default;

    Result<BodyId, PhysicsError> PhysicsWorld::AddBody(const BodyDesc& desc, std::span<const ShapeDesc> shapes)
    {
        CheckProperties(desc);
        Check(IsFinite(desc.pose.position) && IsFinite(desc.pose.rotation),
              "the pose of a physics body must be finite");
        CheckSurfaces(shapes);
        Result<Impl::CreatedShape, PhysicsError> created = Impl::CreateShape(shapes);
        if (!created.has_value())
        {
            return std::unexpected(created.error());
        }
        if (this->impl->physics_system->GetNumBodies() >= this->impl->max_bodies)
        {
            return std::unexpected(this->impl->ReportBodyLimit());
        }

        const JPH::EMotionType motion_type = Impl::GetJoltMotionType(desc);
        JPH::BodyCreationSettings settings(created->shape.GetPtr(), ToJolt(desc.pose.position),
                                           ToNormalizedJolt(desc.pose.rotation), motion_type,
                                           Impl::MakeObjectLayer(created->layer, motion_type));
        // あとで動き方を変えられるようにする。
        settings.mAllowDynamicOrKinematic = true;
        settings.mMaxLinearVelocity = MAX_LINEAR_VELOCITY;
        settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
        settings.mMassPropertiesOverride.mMass = desc.mass;
        if (created->shape->GetMassProperties().mMass <= 0.0f)
        {
            // 三角形の形と平らな凸の形は、質量が 0。Jolt に慣性を求めさせると、0 で割る。ApplyMass と同じ値を渡す。
            settings.mOverrideMassProperties = JPH::EOverrideMassProperties::MassAndInertiaProvided;
            settings.mMassPropertiesOverride.mInertia = JPH::Mat44::sIdentity();
        }

        JPH::BodyInterface& body_interface = this->impl->physics_system->GetBodyInterfaceNoLock();
        JPH::Body* const body = body_interface.CreateBody(settings);
        if (body == nullptr)
        {
            return std::unexpected(this->impl->ReportBodyLimit());
        }
        const JPH::BodyID id = body->GetID();
        this->impl->records[id.GetIndex()] = Impl::BodyRecord{id.GetIndexAndSequenceNumber(), desc};
        this->impl->records[id.GetIndex()].is_trigger_only = created->is_trigger_only;
        this->impl->records[id.GetIndex()].has_trigger = HasTrigger(shapes);
        CopySurfaces(shapes, this->impl->surfaces[id.GetIndex()]);
        CopyShapeData(shapes, this->impl->shape_data[id.GetIndex()]);
        body->SetUseManifoldReduction(CanReduceManifolds(shapes));
        this->impl->ApplyMotion(id, desc);
        body_interface.AddBody(id, motion_type == JPH::EMotionType::Static ? JPH::EActivation::DontActivate
                                                                           : JPH::EActivation::Activate);
        return BodyId{id.GetIndexAndSequenceNumber()};
    }

    void PhysicsWorld::RemoveBody(BodyId body)
    {
        const JPH::BodyID id = this->impl->Resolve(body);
        const JPH::AABox bounds = this->impl->GetBody(id).GetWorldSpaceBounds();
        JPH::BodyInterface& body_interface = this->impl->physics_system->GetBodyInterfaceNoLock();
        body_interface.RemoveBody(id);
        body_interface.DestroyBody(id);
        // 番号は、次に足す体が使い回す。
        if (this->impl->records[id.GetIndex()].is_listed)
        {
            std::erase(this->impl->active_records, id.GetIndex());
        }
        // Trigger だけの体は、周りの体を支えていない。
        const bool wakes_around = !this->impl->records[id.GetIndex()].is_trigger_only;
        this->impl->records[id.GetIndex()] = Impl::BodyRecord{};
        this->impl->surfaces[id.GetIndex()].clear();
        this->impl->shape_data[id.GetIndex()].clear();
        if (wakes_around)
        {
            this->impl->WakeAround(bounds);
        }
    }

    void PhysicsWorld::SetBodyProperties(BodyId body, const BodyDesc& desc)
    {
        const JPH::BodyID id = this->impl->Resolve(body);
        CheckProperties(desc);
        Impl::BodyRecord& record = this->impl->records[id.GetIndex()];
        if (HasSameProperties(record.desc, desc))
        {
            return;
        }
        JPH::Body& jolt_body = this->impl->GetBody(id);
        const JPH::EMotionType previous_motion_type = jolt_body.GetMotionType();
        const JPH::AABox previous_bounds = jolt_body.GetWorldSpaceBounds();

        if (record.desc.motion != desc.motion)
        {
            record.forces = {};
            record.target_position.reset();
            record.target_rotation.reset();
            record.awake_steps = 0;
            // 残すと、Dynamic に変わった体の速度を、次の Step の始めに消す。
            record.is_moving = false;
        }
        record.is_frozen_asleep = false;
        const BodyPose pose = record.desc.pose;
        record.desc = desc;
        record.desc.pose = pose;
        this->impl->ApplyMotion(id, desc);

        if (!jolt_body.IsStatic())
        {
            this->impl->physics_system->GetBodyInterfaceNoLock().ActivateBody(id);
        }
        if (jolt_body.GetMotionType() != previous_motion_type)
        {
            this->impl->WakeAround(previous_bounds);
            this->impl->WakeAround(jolt_body.GetWorldSpaceBounds());
        }
    }

    Result<void, PhysicsError> PhysicsWorld::SetBodyShapes(BodyId body, std::span<const ShapeDesc> shapes)
    {
        const JPH::BodyID id = this->impl->Resolve(body);
        CheckSurfaces(shapes);
        Result<Impl::CreatedShape, PhysicsError> created = Impl::CreateShape(shapes);
        if (!created.has_value())
        {
            return std::unexpected(created.error());
        }
        JPH::Body& jolt_body = this->impl->GetBody(id);
        const JPH::AABox previous_bounds = jolt_body.GetWorldSpaceBounds();
        JPH::BodyInterface& body_interface = this->impl->physics_system->GetBodyInterfaceNoLock();
        // 質量は、渡された値で下で入れ直す。Jolt に任せると、形の密度から求めた質量になる。
        body_interface.SetShape(id, created->shape.GetPtr(), false, JPH::EActivation::DontActivate);
        body_interface.SetObjectLayer(id, Impl::MakeObjectLayer(created->layer, jolt_body.GetMotionType()));
        Impl::BodyRecord& record = this->impl->records[id.GetIndex()];
        const bool was_trigger_only = record.is_trigger_only;
        record.is_trigger_only = created->is_trigger_only;
        record.has_trigger = HasTrigger(shapes);
        Impl::ApplyMass(jolt_body, record.desc, record.is_trigger_only);
        CopySurfaces(shapes, this->impl->surfaces[id.GetIndex()]);
        CopyShapeData(shapes, this->impl->shape_data[id.GetIndex()]);
        body_interface.SetUseManifoldReduction(id, CanReduceManifolds(shapes));
        // Trigger だけの体は、周りの体に触れていない。前と後のうち、触れていた側の周りだけを起こす。
        if (!was_trigger_only)
        {
            this->impl->WakeAround(previous_bounds);
        }
        if (!record.is_trigger_only)
        {
            this->impl->WakeAround(jolt_body.GetWorldSpaceBounds());
        }
        return {};
    }

    void PhysicsWorld::SetBodySurfaces(BodyId body, std::span<const SurfaceMaterial> surfaces)
    {
        const JPH::BodyID id = this->impl->Resolve(body);
        std::vector<SurfaceMaterial>& current = this->impl->surfaces[id.GetIndex()];
        // 数が違うまま進むと、接触のリスナが別の形の値を使う。
        Check(surfaces.size() == current.size(), "the number of physics surfaces must match the shapes of the body");
        for (const SurfaceMaterial& surface : surfaces)
        {
            CheckSurface(surface);
        }
        if (std::ranges::equal(surfaces, current))
        {
            return;
        }
        std::ranges::copy(surfaces, current.begin());
        JPH::BodyInterface& body_interface = this->impl->physics_system->GetBodyInterfaceNoLock();
        const JPH::Body& jolt_body = this->impl->GetBody(id);
        if (!jolt_body.IsStatic())
        {
            body_interface.ActivateBody(id);
        }
        this->impl->WakeAround(jolt_body.GetWorldSpaceBounds());
    }

    BodyPose PhysicsWorld::GetBodyPose(BodyId body) const
    {
        const JPH::Body& jolt_body = this->impl->GetBody(this->impl->Resolve(body));
        const JPH::Quat rotation = jolt_body.GetRotation();
        return {FromJolt(JPH::Vec3(jolt_body.GetPosition())),
                Quaternion{rotation.GetX(), rotation.GetY(), rotation.GetZ(), rotation.GetW()}};
    }

    void PhysicsWorld::SetBodyPose(BodyId body, const BodyPose& pose)
    {
        const JPH::BodyID id = this->impl->Resolve(body);
        Check(IsFinite(pose.position) && IsFinite(pose.rotation), "the pose of a physics body must be finite");
        JPH::Body& jolt_body = this->impl->GetBody(id);
        const JPH::AABox previous_bounds = jolt_body.GetWorldSpaceBounds();
        const JPH::RVec3 previous_position = jolt_body.GetPosition();
        const JPH::Quat previous_rotation = jolt_body.GetRotation();
        this->impl->physics_system->GetBodyInterfaceNoLock().SetPositionAndRotation(
            id, ToJolt(pose.position), ToNormalizedJolt(pose.rotation), JPH::EActivation::DontActivate);
        Impl::BodyRecord& record = this->impl->records[id.GetIndex()];
        record.target_position.reset();
        record.target_rotation.reset();
        record.is_frozen_asleep = false;
        if (record.desc.motion == BodyMotion::Kinematic &&
            (jolt_body.GetPosition() != previous_position || jolt_body.GetRotation() != previous_rotation))
        {
            record.awake_steps = KINEMATIC_AWAKE_STEPS;
            this->impl->ListRecord(record, id.GetIndex());
        }
        // Trigger だけの体は、動かしても周りの眠った体を起こさない。
        if (!record.is_trigger_only)
        {
            this->impl->WakeAround(previous_bounds);
            this->impl->WakeAround(jolt_body.GetWorldSpaceBounds());
        }
    }

    BodyVelocity PhysicsWorld::GetBodyVelocity(BodyId body) const
    {
        const JPH::Body& jolt_body = this->impl->GetBody(this->impl->Resolve(body));
        return {FromJolt(jolt_body.GetLinearVelocity()), FromJolt(jolt_body.GetAngularVelocity())};
    }

    void PhysicsWorld::SetBodyVelocity(BodyId body, const BodyVelocity& velocity)
    {
        const JPH::BodyID id = this->impl->Resolve(body);
        Check(IsFinite(velocity.linear) && IsFinite(velocity.angular), "the velocity of a physics body must be finite");
        const JPH::Body& jolt_body = this->impl->GetBody(id);
        if (jolt_body.IsStatic())
        {
            return;
        }
        const BodyDesc& desc = this->impl->records[id.GetIndex()].desc;
        // 逆慣性を 0 にした軸でも、入れた速さは残る。固定した軸の成分は、ここで消す。
        const JPH::Vec3 angular = Impl::RemoveFrozenAngularVelocity(
            desc, jolt_body.GetRotation(), ScaleWithLimit(ToJolt(velocity.angular), 1.0, MAX_LINEAR_VELOCITY));
        // Kinematic の体では、Jolt の自由度が固定を止めない。
        const JPH::Vec3 linear = Impl::ReplaceFrozenPosition(
            desc, ScaleWithLimit(ToJolt(velocity.linear), 1.0, MAX_LINEAR_VELOCITY), JPH::Vec3::sZero());
        this->impl->physics_system->GetBodyInterfaceNoLock().SetLinearAndAngularVelocity(id, linear, angular);
    }

    void PhysicsWorld::AddBodyForces(BodyId body, const BodyForces& forces)
    {
        const JPH::BodyID id = this->impl->Resolve(body);
        for (const ForceTotals* const totals : {&forces.linear, &forces.angular})
        {
            Check(IsFinite(totals->force) && IsFinite(totals->acceleration) && IsFinite(totals->impulse) &&
                      IsFinite(totals->velocity_change),
                  "the force on a physics body must be finite");
        }
        Impl::BodyRecord& record = this->impl->records[id.GetIndex()];
        if (record.desc.motion != BodyMotion::Dynamic || forces == BodyForces{})
        {
            return;
        }
        this->WakeBody(body);
        if (this->impl->GetBody(id).IsStatic())
        {
            return;
        }
        record.forces.Add(forces);
        this->impl->ListRecord(record, id.GetIndex());
    }

    void PhysicsWorld::MoveKinematicBody(BodyId body, const std::optional<Vector3>& position,
                                         const std::optional<Quaternion>& rotation)
    {
        const JPH::BodyID id = this->impl->Resolve(body);
        Impl::BodyRecord& record = this->impl->records[id.GetIndex()];
        Check(record.desc.motion == BodyMotion::Kinematic, "only a kinematic physics body can be moved to a target");
        Check((!position.has_value() || IsFinite(*position)) && (!rotation.has_value() || IsFinite(*rotation)),
              "the target of a physics body must be finite");
        if (position.has_value())
        {
            record.target_position = position;
        }
        if (rotation.has_value())
        {
            const JPH::Quat normalized = ToNormalizedJolt(*rotation);
            record.target_rotation =
                Quaternion{normalized.GetX(), normalized.GetY(), normalized.GetZ(), normalized.GetW()};
        }
        record.awake_steps = KINEMATIC_AWAKE_STEPS;
        this->impl->ListRecord(record, id.GetIndex());
        this->impl->physics_system->GetBodyInterfaceNoLock().ActivateBody(id);
    }

    void PhysicsWorld::SleepBody(BodyId body)
    {
        const JPH::BodyID id = this->impl->Resolve(body);
        Impl::BodyRecord& record = this->impl->records[id.GetIndex()];
        if (record.desc.motion != BodyMotion::Dynamic)
        {
            return;
        }
        record.forces = {};
        if (this->impl->GetBody(id).IsStatic())
        {
            record.is_frozen_asleep = true;
            return;
        }
        this->impl->physics_system->GetBodyInterfaceNoLock().DeactivateBody(id);
    }

    void PhysicsWorld::WakeBody(BodyId body)
    {
        const JPH::BodyID id = this->impl->Resolve(body);
        Impl::BodyRecord& record = this->impl->records[id.GetIndex()];
        if (record.desc.motion != BodyMotion::Dynamic)
        {
            return;
        }
        if (this->impl->GetBody(id).IsStatic())
        {
            record.is_frozen_asleep = false;
            return;
        }
        this->impl->physics_system->GetBodyInterfaceNoLock().ActivateBody(id);
    }

    Vector3 PhysicsWorld::GetBodyCenterOfMass(BodyId body) const
    {
        const JPH::Body& jolt_body = this->impl->GetBody(this->impl->Resolve(body));
        return FromJolt(JPH::Vec3(jolt_body.GetCenterOfMassPosition()));
    }

    Bounds PhysicsWorld::GetBodyBounds(BodyId body) const
    {
        const JPH::AABox& bounds = this->impl->GetBody(this->impl->Resolve(body)).GetWorldSpaceBounds();
        return Bounds{{bounds.mMin.GetX(), bounds.mMin.GetY(), bounds.mMin.GetZ()},
                      {bounds.mMax.GetX(), bounds.mMax.GetY(), bounds.mMax.GetZ()}};
    }

    bool PhysicsWorld::IsBodySleeping(BodyId body) const
    {
        const JPH::BodyID id = this->impl->Resolve(body);
        const Impl::BodyRecord& record = this->impl->records[id.GetIndex()];
        if (record.desc.motion == BodyMotion::Kinematic)
        {
            return record.awake_steps == 0;
        }
        const JPH::Body& jolt_body = this->impl->GetBody(id);
        if (record.desc.motion == BodyMotion::Dynamic && jolt_body.IsStatic())
        {
            return record.is_frozen_asleep;
        }
        return !jolt_body.IsActive();
    }

    bool PhysicsWorld::IsBodyActive(BodyId body) const
    {
        return this->impl->GetBody(this->impl->Resolve(body)).IsActive();
    }

    std::span<const ContactInfo> PhysicsWorld::GetContacts() const
    {
        return this->impl->contact_collector.GetContacts();
    }

    uint32_t PhysicsWorld::GetBodyCount() const
    {
        return this->impl->physics_system->GetNumBodies();
    }

    void PhysicsWorld::SetGravity(const Vector3& gravity)
    {
        Check(IsFinite(gravity), "the gravity must be finite");
        const JPH::Vec3 new_gravity = ToJolt(gravity);
        if (new_gravity == this->impl->physics_system->GetGravity())
        {
            return;
        }
        this->impl->physics_system->SetGravity(new_gravity);
        this->impl->WakeAllMoving();
    }

    void PhysicsWorld::SetLayerCollisionMatrix(std::span<const uint32_t> matrix)
    {
        Check(matrix.size() == LAYER_COUNT, "the layer collision matrix must have 32 elements");
        if (std::ranges::equal(matrix, this->impl->matrix))
        {
            return;
        }
        std::ranges::copy(matrix, this->impl->matrix.begin());

        // Jolt は、2 つの体の相対の姿勢がほぼ同じなら、前の接触を使い回し、形ごとの判定を呼ばない。
        // レイヤーが混ざる体は、起こすだけでは載ったまま残るので、接触の記録を捨てる。
        // レイヤーが 1 つの体どうしは、体の組の判定で先に外れるので要らない。
        JPH::BodyInterface& body_interface = this->impl->physics_system->GetBodyInterfaceNoLock();
        for (const Impl::BodyRecord& record : this->impl->records)
        {
            if (record.id == 0xffffffffu)
            {
                continue;
            }
            const JPH::BodyID id(record.id);
            if ((this->impl->GetBody(id).GetObjectLayer() & LAYER_MASK) == MIXED_LAYER)
            {
                body_interface.InvalidateContactCache(id);
            }
        }
        this->impl->WakeAllMoving();
    }

    void PhysicsWorld::Step(float delta_seconds)
    {
        Check(std::isfinite(delta_seconds) && delta_seconds > 0.0f, "the physics step must be greater than 0");
        const JPH::Vec3 gravity = this->impl->physics_system->GetGravity();
        this->impl->contact_listener->SetStep({gravity.GetX(), gravity.GetY(), gravity.GetZ()}, delta_seconds);
        // 体を動かす前に調べる。Jolt の接触も、刻みの始めの位置で決まるため。
        this->impl->contact_collector.Clear();
        this->impl->CollectQueriedContacts();
        // 調べた組が、Jolt の接触の置き場を使わないようにする。使うと、触れたままの組が抜けて、離れたことになる。
        this->impl->contact_collector.ReserveForListener();
        this->impl->ApplyCommands(delta_seconds);
        JPH::EPhysicsUpdateError errors = JPH::EPhysicsUpdateError::None;
        {
            const StepAllocationScope scope(this->impl->step_cache);
            errors = this->impl->physics_system->Update(delta_seconds, 1, this->impl->temp_allocator.get(),
                                                        this->impl->job_system.get());
        }
        this->impl->FinishCommands();
        this->impl->contact_collector.MergeFaces(
            *this->impl->physics_system,
            this->impl->physics_system->GetPhysicsSettings().mContactNormalCosMaxDeltaRotation);
        this->impl->ReportStepErrors(errors);
        if (this->impl->contact_collector.HasDropped() && !this->impl->is_contact_drop_reported)
        {
            this->impl->is_contact_drop_reported = true;
            LogError("Physics", "The list of contacts is full. Some contact events were lost.");
        }
    }
}
